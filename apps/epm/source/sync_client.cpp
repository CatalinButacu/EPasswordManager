#include <epm/app/sync_client.hpp>

#include <epm/app/session.hpp>

#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QSaveFile>
#include <QtEndian>
#include <algorithm>
#include <cstddef>
#include <limits>
#include <optional>
#include <span>
#include <string_view>
#include <utility>

import epm.crypto;
import epm.sync;

using epm::app::Session;
using epm::app::SyncClient;

// ---------------------------------------------------------------------------------------------------------------------

namespace
{
  namespace crypto = epm::crypto;
  namespace sync = epm::sync;

  constexpr auto vaultPath = "/v1/vault";
  constexpr auto devicesPath = "/v1/devices";
  constexpr auto accountsPath = "/v1/accounts";
  constexpr qsizetype idSize = 32;
  constexpr qsizetype fingerprintSize = 32;
  constexpr qsizetype stateSize = 4 + 2 * idSize + crypto::sign_secret_size + 16 + fingerprintSize;
  constexpr qsizetype maxStateFile = stateSize + 64;
  constexpr qsizetype maxReply = 4 * ((sync::max_blob_bytes + 2) / 3) + 4096;
  constexpr int conflictRetries = 3;
  constexpr qint64 activationInterval = 5 * 60;

  struct Identity
  {
    crypto::SecretBuffer secret;
    QByteArray account;
    QByteArray device;
    quint64 revision = 0;
    qint64 lastSent = 0;
    QByteArray fingerprint = QByteArray(fingerprintSize, '\0');
  };

  struct WipedBytes
  {
    QByteArray data;

    ~WipedBytes()
    {
      crypto::wipe(data.data(), static_cast<std::size_t>(data.size()));
    }
  };

  // -------------------------------------------------------------------------------------------------------------------

  auto bytesOf(QByteArrayView text) -> std::span<const std::byte>
  {
    return std::as_bytes(std::span{text.data(), static_cast<std::size_t>(text.size())});
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto asView(QByteArrayView text) -> std::string_view
  {
    return {text.data(), static_cast<std::size_t>(text.size())};
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto validOrigin(const QUrl& url) -> bool
  {
    if (!url.isValid() || url.host().isEmpty() || url.authority().contains(QLatin1Char('@')) || url.hasQuery() ||
        url.hasFragment() || (!url.path().isEmpty() && url.path() != QStringLiteral("/")))
    {
      return false;
    }
    if (url.scheme() == QStringLiteral("https"))
    {
      return true;
    }
    const auto host = url.host();
    return EPM_SYNC_TEST_PROFILE && url.scheme() == QStringLiteral("http") &&
           (host == QStringLiteral("127.0.0.1") || host == QStringLiteral("localhost") ||
            host.endsWith(QStringLiteral(".localhost")));
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto jsonBody(const QJsonObject& object) -> QByteArray
  {
    return QJsonDocument{object}.toJson(QJsonDocument::Compact);
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto validId(QByteArrayView id) -> bool
  {
    return id.size() == idSize && std::ranges::all_of(id, [](char ch) -> bool
                                                      { return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f'); });
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto serverTime(const SyncClient::Response& response) -> qint64
  {
    const auto stamp = response.headers.value("x-epm-server-time");
    if (!stamp.isEmpty())
    {
      bool ok = false;
      const qint64 seconds = stamp.toLongLong(&ok);
      return ok ? seconds : 0;
    }
    const auto date = QDateTime::fromString(QString::fromLatin1(response.headers.value("date")), Qt::RFC2822Date);
    return date.isValid() ? date.toSecsSinceEpoch() : 0;
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto revisionOf(const QJsonValue& value) -> std::optional<quint64>
  {
    constexpr qint64 invalid = -1;
    const auto revision = value.toInteger(invalid);
    if (revision < 1)
    {
      return std::nullopt;
    }
    return static_cast<quint64>(revision);
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto vaultOf(const QJsonValue& value) -> QByteArray
  {
    const auto base64 = value.toString().toLatin1();
    auto blob = QByteArray::fromBase64Encoding(base64, QByteArray::AbortOnBase64DecodingErrors);
    if (!blob || blob.decoded.size() > static_cast<qsizetype>(sync::max_blob_bytes))
    {
      return {};
    }
    return std::move(blob.decoded);
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto serverError(int status, const QJsonValue& data) -> QString
  {
    const auto error = data[QStringLiteral("error")].toString();
    if ((status == 401 || status == 403) && error == QStringLiteral("mfa"))
    {
      return SyncClient::tr("Authenticator setup or verification is required.");
    }
    if (status == 401 && error == QStringLiteral("device"))
    {
      return SyncClient::tr("This device is no longer registered, or the sync account was deleted.");
    }
    if (status == 401 && error == QStringLiteral("clock"))
    {
      return SyncClient::tr("Your clock is wrong; sync is paused.");
    }
    if (status == 404 && error == QStringLiteral("account"))
    {
      return SyncClient::tr("The sync account no longer exists.");
    }
    return SyncClient::tr("The sync server rejected the request (HTTP %1).").arg(status);
  }
}

// ---------------------------------------------------------------------------------------------------------------------

struct SyncClient::State
{
  using Handler = std::function<void(int, const QJsonValue&)>;

  SyncClient& owner;
  Session& session;
  Transport transport;
  QUrl url;
  Clock clock;
  QString path;
  QString error;
  std::optional<Identity> identity;
  std::optional<Identity> registering;
  std::optional<Identity> joining;
  QByteArray joinedBlob;
  Done completion;
  std::optional<qint64> lastSyncAttempt;
  quint64 operation = 0;
  bool busy = false;
  bool scheduled = false;
  bool requested = false;
  bool localDirty = false;
  bool adopting = false;

  State(SyncClient& client, Session& vault, Transport wire, QUrl origin, Clock time);

  auto notify() -> void;
  auto onSessionChanged() -> void;
  auto load() -> void;
  auto persist(const Identity& key) -> bool;
  auto clearLocal() -> bool;
  auto schedule() -> void;
  auto start(Done& done, bool needsIdentity) -> bool;
  auto reject(QString message, Done done = {}) -> void;
  auto finish(int status, QString message = {}, QJsonValue data = {}) -> void;
  auto send(Identity& key, QByteArray method, QByteArray path, QByteArray body, Handler handler) -> void;
  auto command(QByteArray method, QByteArray path, QByteArray body, int expected, Done done, QString field = {},
               bool clear = false, bool syncAfter = false) -> void;
  auto registerDevice(QByteArray path, QJsonObject body, bool join, Done done) -> void;
  auto downloadJoin() -> void;
  auto fetchVault(int retries, bool full = false) -> void;
  auto uploadVault(quint64 base, Session::SyncSnapshot snapshot, int retries) -> void;
};

// ---------------------------------------------------------------------------------------------------------------------

SyncClient::State::State(SyncClient& client, Session& vault, Transport wire, QUrl origin, Clock time)
    : owner{client}, session{vault}, transport{std::move(wire)}, url{std::move(origin)}, clock{std::move(time)},
      path{vault.vaultPath_ + QStringLiteral(".sync")}
{
  if (!clock)
  {
    clock = &QDateTime::currentSecsSinceEpoch;
  }
}

// ---------------------------------------------------------------------------------------------------------------------

auto SyncClient::State::notify() -> void
{
  QMetaObject::invokeMethod(&owner, [this]() -> void { emit owner.changed(); }, Qt::QueuedConnection);
}

// ---------------------------------------------------------------------------------------------------------------------

auto SyncClient::State::onSessionChanged() -> void
{
  if (adopting || !owner.available())
  {
    return;
  }
  requested = false;
  localDirty = false;
  identity.reset();
  if (busy || session.unlocked())
  {
    joining.reset();
    joinedBlob.clear();
  }
  if (session.unlocked())
  {
    load();
    localDirty = identity && session.syncFingerprint() != identity->fingerprint;
    schedule();
  }
  if (busy)
  {
    finish(0, tr("Sync stopped because the vault session changed."));
    return;
  }
  notify();
}

// ---------------------------------------------------------------------------------------------------------------------

auto SyncClient::State::load() -> void
{
  QFile file{path};
  if (!file.exists())
  {
    return;
  }
  const auto failed = [this]() -> void
  {
    reject(tr("The encrypted sync state could not be read."));
  };
  if (!file.open(QIODevice::ReadOnly) || file.size() > maxStateFile)
  {
    failed();
    return;
  }
  const auto sealed = file.read(maxStateFile + 1);
  auto plain = session.protectSyncState(sealed, true);
  if (!plain)
  {
    failed();
    return;
  }
  const WipedBytes state{std::move(*plain)};
  const QByteArrayView data{state.data};
  if (data.size() != stateSize || !data.startsWith("EPS1"))
  {
    failed();
    return;
  }
  const auto account = data.sliced(4, idSize);
  const auto device = data.sliced(4 + idSize, idSize);
  auto secret = crypto::SecretBuffer::allocate(crypto::sign_secret_size);
  if (!secret || !validId(account) || !validId(device))
  {
    failed();
    return;
  }
  const auto key = data.sliced(4 + 2 * idSize, crypto::sign_secret_size);
  std::ranges::copy(bytesOf(key), secret->bytes().begin());
  const auto* fields = key.end();
  const auto revision = qFromBigEndian<quint64>(fields);
  const auto time = qFromBigEndian<qint64>(fields + 8);
  if (time < 1 || revision > static_cast<quint64>(std::numeric_limits<qint64>::max()))
  {
    failed();
    return;
  }
  identity.emplace(Identity{std::move(*secret), account.toByteArray(), device.toByteArray(), revision, time,
                            QByteArray(fields + 16, fingerprintSize)});
  error.clear();
}

// ---------------------------------------------------------------------------------------------------------------------

auto SyncClient::State::persist(const Identity& key) -> bool
{
  WipedBytes data{QByteArray(stateSize, '\0')};
  char* position = data.data.data();
  position = std::ranges::copy(QByteArrayView{"EPS1"}, position).out;
  position = std::ranges::copy(key.account, position).out;
  position = std::ranges::copy(key.device, position).out;
  for (const auto byte : key.secret.bytes())
  {
    *position++ = static_cast<char>(byte);
  }
  qToBigEndian(key.revision, position);
  qToBigEndian(key.lastSent, position + 8);
  std::ranges::copy(key.fingerprint, position + 16);
  const auto sealed = session.protectSyncState(data.data, false);
  QSaveFile file{path};
  return sealed && file.open(QIODevice::WriteOnly) && file.write(*sealed) == sealed->size() && file.commit();
}

// ---------------------------------------------------------------------------------------------------------------------

auto SyncClient::State::clearLocal() -> bool
{
  const bool removed = !QFileInfo::exists(path) || QFile::remove(path);
  if (removed)
  {
    requested = false;
    localDirty = false;
    identity.reset();
    joining.reset();
    joinedBlob.clear();
  }
  return removed;
}

// ---------------------------------------------------------------------------------------------------------------------

auto SyncClient::State::schedule() -> void
{
  if (!identity || !session.unlocked())
  {
    return;
  }
  requested = true;
  if (busy || scheduled)
  {
    return;
  }
  scheduled = true;
  QMetaObject::invokeMethod(
      &owner,
      [this]() -> void
      {
        scheduled = false;
        if (requested && !busy && identity && session.unlocked())
        {
          owner.syncNow();
        }
      },
      Qt::QueuedConnection);
}

// ---------------------------------------------------------------------------------------------------------------------

auto SyncClient::State::start(Done& done, bool needsIdentity) -> bool
{
  QString message;
  if (!owner.available())
  {
    message = tr("Sync is not available.");
  }
  else if (busy)
  {
    message = tr("Another sync operation is in progress.");
  }
  else if (needsIdentity && (!session.unlocked() || !identity))
  {
    message = tr("An unlocked vault with sync configured is required.");
  }
  if (!message.isEmpty())
  {
    reject(std::move(message), std::move(done));
    return false;
  }
  busy = true;
  completion = std::move(done);
  error.clear();
  ++operation;
  notify();
  return true;
}

// ---------------------------------------------------------------------------------------------------------------------

auto SyncClient::State::reject(QString message, Done done) -> void
{
  error = message;
  notify();
  if (done)
  {
    done({0, std::move(message), {}});
  }
}

// ---------------------------------------------------------------------------------------------------------------------

auto SyncClient::State::finish(int status, QString message, QJsonValue data) -> void
{
  ++operation;
  busy = false;
  registering.reset();
  error = message;
  auto done = std::exchange(completion, {});
  notify();
  if (requested)
  {
    schedule();
  }
  if (done)
  {
    done({status, std::move(message), std::move(data)});
  }
}

// ---------------------------------------------------------------------------------------------------------------------

auto SyncClient::State::send(Identity& key, QByteArray method, QByteArray requestPath, QByteArray body, Handler handler)
    -> void
{
  const qint64 now = clock();
  if (now < 1 || key.lastSent == std::numeric_limits<qint64>::max() ||
      (key.lastSent >= now && key.lastSent - now >= sync::max_clock_skew_seconds))
  {
    finish(0, tr("Your clock is wrong; sync is paused."));
    return;
  }
  const qint64 time = std::max(now, key.lastSent + 1);
  const auto signature =
      sync::sign_request(key.secret.bytes(), asView(method), asView(requestPath), time, bytesOf(body));
  if (!signature)
  {
    finish(0, tr("The sync request could not be signed."));
    return;
  }
  key.lastSent = time;
  Request req{std::move(method), std::move(requestPath), {}, std::move(body)};
  req.headers.insert("x-epm-time", QByteArray::number(time));
  req.headers.insert("x-epm-signature", QByteArray::fromStdString(*signature));
  if (!key.account.isEmpty())
  {
    req.headers.insert("x-epm-account", key.account);
    req.headers.insert("x-epm-device", key.device);
  }
  if (identity && &key == &*identity && !persist(key))
  {
    finish(0, tr("The encrypted sync state could not be saved."));
    return;
  }
  const QPointer<SyncClient> self{&owner};
  const auto token = operation;
  QMetaObject::invokeMethod(
      &owner,
      [this, self, token, req = std::move(req), handler = std::move(handler)]() mutable -> void
      {
        if (token != operation)
        {
          return;
        }
        transport(url, std::move(req),
                  [self, token, handler = std::move(handler)](Response response) mutable -> void
                  {
                    if (!self)
                    {
                      return;
                    }
                    QMetaObject::invokeMethod(
                        self,
                        [self, token, handler = std::move(handler), response = std::move(response)]() mutable -> void
                        {
                          WipedBytes body{std::move(response.body)};
                          auto& state = *self->state_;
                          if (token != state.operation)
                          {
                            return;
                          }
                          if (response.status == 0 || body.data.size() > maxReply)
                          {
                            state.finish(0,
                                         tr("The sync server could not be reached or returned an oversized response."));
                            return;
                          }
                          const auto now = state.clock();
                          const auto remote = serverTime(response);
                          if (remote <= 0)
                          {
                            state.finish(response.status, tr("The sync server did not provide a valid clock."));
                            return;
                          }
                          if (now <= 0 || std::max(now, remote) - std::min(now, remote) > sync::max_clock_skew_seconds)
                          {
                            state.finish(response.status, tr("Your clock is wrong; sync is paused."));
                            return;
                          }
                          const auto json = QJsonDocument::fromJson(body.data);
                          const QJsonValue data = json.isArray() ? QJsonValue{json.array()} : QJsonValue{json.object()};
                          handler(response.status, data);
                        },
                        Qt::QueuedConnection);
                  });
      },
      Qt::QueuedConnection);
}

// ---------------------------------------------------------------------------------------------------------------------

auto SyncClient::State::command(QByteArray method, QByteArray requestPath, QByteArray body, int expected, Done done,
                                QString field, bool clear, bool syncAfter) -> void
{
  if (!start(done, true))
  {
    return;
  }
  send(*identity, std::move(method), std::move(requestPath), std::move(body),
       [this, expected, field = std::move(field), clear, syncAfter](int status, const QJsonValue& data) -> void
       {
         if (status != expected)
         {
           finish(status, serverError(status, data));
           return;
         }
         if ((!field.isEmpty() && data[field].toString().isEmpty()) ||
             (expected == 200 && field.isEmpty() && !data.isArray()))
         {
           finish(status, tr("The sync server returned an invalid response."));
           return;
         }
         if (clear && !clearLocal())
         {
           finish(status, tr("The server removed the account or device, but local sync state could not be removed."));
           return;
         }
         if (syncAfter)
         {
           requested = true;
         }
         finish(status, {}, data);
       });
}

// ---------------------------------------------------------------------------------------------------------------------

auto SyncClient::State::registerDevice(QByteArray requestPath, QJsonObject body, bool join, Done done) -> void
{
  if (busy)
  {
    reject(tr("Another sync operation is in progress."), std::move(done));
    return;
  }
  if (joining || identity || QFileInfo::exists(path) ||
      (join ? session.unlocked() || session.vaultExists() : !session.unlocked()))
  {
    reject(join ? tr("Joining requires a device with no local vault or sync state.")
                : tr("Creating a sync account requires an unlocked vault without sync state."),
           std::move(done));
    return;
  }
  if (!start(done, false))
  {
    return;
  }
  auto keys = crypto::make_sign_keys();
  if (!keys)
  {
    finish(0, tr("The device key could not be created."));
    return;
  }
  body.insert(QStringLiteral("device_key"), QString::fromStdString(crypto::to_base64(keys->public_key)));
  registering.emplace();
  registering->secret = std::move(keys->secret);
  send(*registering, "POST", std::move(requestPath), jsonBody(body),
       [this, join](int status, const QJsonValue& data) -> void
       {
         if (status != 201)
         {
           finish(status, serverError(status, data));
           return;
         }
         registering->account = data[QStringLiteral("account")].toString().toLatin1();
         registering->device = data[QStringLiteral("device")].toString().toLatin1();
         if (!validId(registering->account) || !validId(registering->device))
         {
           finish(status, tr("The sync server returned invalid device details."));
           return;
         }
         if (join)
         {
           joining.emplace(std::move(*registering));
           registering.reset();
           downloadJoin();
           return;
         }
         identity.emplace(std::move(*registering));
         localDirty = true;
         if (!persist(*identity))
         {
           finish(status, tr("The encrypted sync state could not be saved."));
           return;
         }
         finish(status, {}, data);
       });
}

// ---------------------------------------------------------------------------------------------------------------------

auto SyncClient::State::downloadJoin() -> void
{
  send(*joining, "GET", vaultPath, {},
       [this](int status, const QJsonValue& data) -> void
       {
         if (status != 200)
         {
           finish(status, serverError(status, data));
           return;
         }
         const auto revision = revisionOf(data[QStringLiteral("revision")]);
         auto blob = vaultOf(data[QStringLiteral("blob")]);
         if (!revision || blob.isEmpty())
         {
           finish(status, tr("The sync server returned an invalid vault."));
           return;
         }
         joining->revision = *revision;
         joinedBlob = std::move(blob);
         finish(status);
       });
}

// ---------------------------------------------------------------------------------------------------------------------

auto SyncClient::State::fetchVault(int retries, bool full) -> void
{
  const auto known = identity->revision;
  const bool incremental = known != 0 && !full;
  const auto getPath = incremental ? QByteArray{"/v1/vault/since/"} + QByteArray::number(known) : QByteArray{vaultPath};
  send(*identity, "GET", getPath, {},
       [this, known, retries, incremental, full](int status, const QJsonValue& data) -> void
       {
         if (status == 204 && incremental)
         {
           if (session.syncFingerprint() == identity->fingerprint)
           {
             localDirty = false;
             finish(status);
           }
           else
           {
             localDirty = true;
             fetchVault(retries, true);
           }
           return;
         }
         quint64 base = known;
         QByteArray remote;
         if (status == 200)
         {
           const auto revision = revisionOf(data[QStringLiteral("revision")]);
           remote = vaultOf(data[QStringLiteral("blob")]);
           if (!revision || *revision < known || (incremental && *revision == known) || remote.isEmpty())
           {
             finish(status, tr("The sync server returned an invalid vault or revision."));
             return;
           }
           base = *revision;
         }
         else if (!(status == 404 && known == 0 && data[QStringLiteral("error")].toString() == QStringLiteral("vault")))
         {
           finish(status, serverError(status, data));
           return;
         }
         const auto token = operation;
         auto snapshot = session.syncSnapshot(remote, full);
         if (token != operation)
         {
           return;
         }
         if (!snapshot)
         {
           finish(status, snapshot.error());
           return;
         }
         if (snapshot->matchesRemote && !full)
         {
           identity->revision = base;
           identity->fingerprint = std::move(snapshot->fingerprint);
           if (!persist(*identity))
           {
             finish(status, tr("The encrypted sync state could not be saved."));
             return;
           }
           localDirty = requested;
           finish(status);
           return;
         }
         uploadVault(base, std::move(*snapshot), retries);
       });
}

// ---------------------------------------------------------------------------------------------------------------------

auto SyncClient::State::uploadVault(quint64 base, Session::SyncSnapshot snapshot, int retries) -> void
{
  if (snapshot.blob.size() > static_cast<qsizetype>(sync::max_blob_bytes))
  {
    finish(0, tr("The vault is too large to sync."));
    return;
  }
  const QJsonObject body{{QStringLiteral("base"), static_cast<qint64>(base)},
                         {QStringLiteral("blob"), QString::fromLatin1(snapshot.blob.toBase64())}};
  send(*identity, "PUT", vaultPath, jsonBody(body),
       [this, base, retries, fingerprint = std::move(snapshot.fingerprint)](int status, const QJsonValue& data) -> void
       {
         if (status == 409 && retries > 0)
         {
           fetchVault(retries - 1);
           return;
         }
         if (status != 200)
         {
           finish(status, serverError(status, data));
           return;
         }
         const auto revision = revisionOf(data[QStringLiteral("revision")]);
         if (!revision || *revision != base + 1)
         {
           finish(status, tr("The sync server returned an invalid vault revision."));
           return;
         }
         identity->revision = *revision;
         identity->fingerprint = fingerprint;
         if (!persist(*identity))
         {
           finish(status, tr("The encrypted sync state could not be saved."));
           return;
         }
         localDirty = requested;
         finish(status);
       });
}

// ---------------------------------------------------------------------------------------------------------------------

SyncClient::SyncClient(Session& session, Transport transport, QUrl baseUrl, Clock clock)
    : state_{std::make_unique<State>(*this, session, std::move(transport), std::move(baseUrl), std::move(clock))}
{
  connect(&session, &Session::unlockedChanged, this, [this]() -> void { state_->onSessionChanged(); });
  connect(&session, &Session::vaultSaved, this,
          [this]() -> void
          {
            state_->localDirty = true;
            state_->schedule();
          });
  state_->onSessionChanged();
}

// ---------------------------------------------------------------------------------------------------------------------

SyncClient::~SyncClient() = default;

// ---------------------------------------------------------------------------------------------------------------------

auto SyncClient::configuredUrl() -> QUrl
{
  QString value = QStringLiteral(EPM_SYNC_BASE_URL);
  if (EPM_SYNC_TEST_PROFILE && qEnvironmentVariableIsSet("EPM_SYNC_BASE_URL"))
  {
    value = qEnvironmentVariable("EPM_SYNC_BASE_URL");
  }
  return QUrl{value, QUrl::StrictMode};
}

// ---------------------------------------------------------------------------------------------------------------------

auto SyncClient::networkTransport(QNetworkAccessManager& network) -> Transport
{
  return [&network](const QUrl& origin, Request request, Reply reply) -> void
  {
    const WipedBytes body{std::move(request.body)};
    if (!validOrigin(origin))
    {
      reply({});
      return;
    }
    QUrl url = origin;
    url.setPath(QString::fromLatin1(request.path));
    QNetworkRequest wire{url};
    wire.setTransferTimeout(30'000);
    wire.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    wire.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    wire.setAttribute(QNetworkRequest::CacheSaveControlAttribute, false);
    wire.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    wire.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    wire.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    for (auto it = request.headers.cbegin(); it != request.headers.cend(); ++it)
    {
      wire.setRawHeader(it.key(), it.value());
    }
    auto* response = network.sendCustomRequest(wire, request.method, body.data);
    response->setReadBufferSize(maxReply + 1);
    connect(response, &QNetworkReply::readyRead, response,
            [response]() -> void
            {
              if (response->bytesAvailable() > maxReply)
              {
                response->abort();
              }
            });
    connect(response, &QNetworkReply::finished, response,
            [response, reply = std::move(reply)]() -> void
            {
              response->deleteLater();
              const auto status = response->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
              const auto error = response->error();
              if (response->bytesAvailable() > maxReply ||
                  (error != QNetworkReply::NoError && (error < 200 || (error >= 300 && error < 400))) ||
                  (status >= 300 && status < 400))
              {
                reply({});
                return;
              }
              Response result{status, {}, response->readAll()};
              result.headers.insert("date", response->rawHeader("Date"));
              result.headers.insert("x-epm-server-time", response->rawHeader("X-EPM-Server-Time"));
              reply(std::move(result));
            });
  };
}

// ---------------------------------------------------------------------------------------------------------------------

auto SyncClient::available() const -> bool
{
  return state_->transport && validOrigin(state_->url);
}

// ---------------------------------------------------------------------------------------------------------------------

auto SyncClient::configured() const -> bool
{
  return available() && (state_->identity || QFileInfo::exists(state_->path));
}

// ---------------------------------------------------------------------------------------------------------------------

auto SyncClient::busy() const -> bool
{
  return state_->busy;
}

// ---------------------------------------------------------------------------------------------------------------------

auto SyncClient::pendingJoin() const -> bool
{
  return state_->joining.has_value();
}

// ---------------------------------------------------------------------------------------------------------------------

auto SyncClient::joinReady() const -> bool
{
  return !state_->joinedBlob.isEmpty();
}

// ---------------------------------------------------------------------------------------------------------------------

auto SyncClient::error() const -> QString
{
  return state_->error;
}

// ---------------------------------------------------------------------------------------------------------------------

auto SyncClient::createAccount(const QString& invite, Done done) -> void
{
  state_->registerDevice(accountsPath, {{QStringLiteral("invite"), invite}}, false, std::move(done));
}

// ---------------------------------------------------------------------------------------------------------------------

auto SyncClient::beginMfa(Done done) -> void
{
  state_->command("POST", "/v1/mfa", {}, 201, std::move(done), QStringLiteral("secret"));
}

// ---------------------------------------------------------------------------------------------------------------------

auto SyncClient::beginMfa(Factor factor, const QString& code, Done done) -> void
{
  const auto field = factor == Factor::Totp ? QStringLiteral("code") : QStringLiteral("recovery");
  state_->command("POST", "/v1/mfa", jsonBody({{field, code}}), 201, std::move(done), QStringLiteral("secret"));
}

// ---------------------------------------------------------------------------------------------------------------------

auto SyncClient::confirmMfa(const QString& totp, Done done) -> void
{
  state_->command("POST", "/v1/mfa/confirm", jsonBody({{QStringLiteral("code"), totp}}), 200, std::move(done),
                  QStringLiteral("recovery"), false, true);
}

// ---------------------------------------------------------------------------------------------------------------------

auto SyncClient::pairingCode(Done done) -> void
{
  state_->command("POST", "/v1/pairing", {}, 201, std::move(done), QStringLiteral("code"));
}

// ---------------------------------------------------------------------------------------------------------------------

auto SyncClient::join(const QString& pairing, Factor factor, const QString& code, Done done) -> void
{
  const auto field = factor == Factor::Totp ? QStringLiteral("totp") : QStringLiteral("recovery");
  state_->registerDevice(devicesPath, {{QStringLiteral("code"), pairing}, {field, code}}, true, std::move(done));
}

// ---------------------------------------------------------------------------------------------------------------------

auto SyncClient::resumeJoin(Done done) -> void
{
  if (!pendingJoin() || state_->session.vaultExists() || state_->session.unlocked())
  {
    state_->reject(tr("There is no pending join without a local vault."), std::move(done));
    return;
  }
  if (state_->start(done, false))
  {
    state_->downloadJoin();
  }
}

// ---------------------------------------------------------------------------------------------------------------------

auto SyncClient::unlockJoinedVault(const QString& password) -> bool
{
  if (!joinReady() || busy())
  {
    state_->reject(tr("No downloaded vault is ready to unlock."));
    return false;
  }
  auto fingerprint = state_->session.installJoinedVault(state_->joinedBlob, password);
  if (!fingerprint)
  {
    state_->reject(state_->session.error());
    return false;
  }
  state_->joining->fingerprint = std::move(*fingerprint);
  if (!state_->persist(*state_->joining))
  {
    const bool rolledBack = state_->session.rollbackJoinedVault();
    state_->reject(rolledBack ? tr("The encrypted sync state could not be saved. Try unlocking the download again.")
                              : tr("The encrypted sync state could not be saved or the downloaded vault removed."));
    return false;
  }
  state_->identity.emplace(std::move(*state_->joining));
  state_->joining.reset();
  state_->joinedBlob.clear();
  state_->adopting = true;
  state_->session.afterUnlock();
  state_->adopting = false;
  if (!state_->session.unlocked())
  {
    state_->identity.reset();
  }
  state_->error.clear();
  state_->notify();
  state_->schedule();
  return true;
}

// ---------------------------------------------------------------------------------------------------------------------

auto SyncClient::syncNow(Done done) -> void
{
  if (state_->start(done, true))
  {
    state_->requested = false;
    state_->lastSyncAttempt = std::max(qint64{0}, state_->clock());
    state_->fetchVault(conflictRetries);
  }
}

// ---------------------------------------------------------------------------------------------------------------------

auto SyncClient::listDevices(Done done) -> void
{
  state_->command("GET", devicesPath, {}, 200, std::move(done));
}

// ---------------------------------------------------------------------------------------------------------------------

auto SyncClient::removeDevice(const QString& id, Done done) -> void
{
  const auto device = id.toLatin1();
  if (!validId(device))
  {
    state_->reject(tr("The device ID is invalid."), std::move(done));
    return;
  }
  const bool self = state_->identity && state_->identity->device == device;
  state_->command("DELETE", QByteArray{devicesPath} + '/' + device, {}, 204, std::move(done), {}, self);
}

// ---------------------------------------------------------------------------------------------------------------------

auto SyncClient::deleteAccount(Done done) -> void
{
  state_->command("DELETE", accountsPath, {}, 204, std::move(done), {}, true);
}

// ---------------------------------------------------------------------------------------------------------------------

auto SyncClient::turnOff() -> bool
{
  if (!state_->clearLocal())
  {
    state_->reject(tr("The encrypted sync state could not be removed."));
    return false;
  }
  if (busy())
  {
    state_->finish(0, tr("Sync was turned off before the operation completed."));
  }
  else
  {
    state_->error.clear();
    state_->notify();
  }
  return true;
}

// ---------------------------------------------------------------------------------------------------------------------

auto SyncClient::applicationActivated() -> void
{
  if (!busy() && state_->identity && state_->session.unlocked())
  {
    const auto now = state_->clock();
    const auto last = state_->lastSyncAttempt;
    if (state_->localDirty || !last || (now >= *last && now - *last >= activationInterval))
    {
      state_->schedule();
    }
  }
}

// ---------------------------------------------------------------------------------------------------------------------
