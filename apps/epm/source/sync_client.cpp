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
#include <QScopedValueRollback>
#include <QTimer>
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

// -------------------------------------------------------------------------------------------------

namespace
{
  namespace crypto = epm::crypto;
  namespace sync = epm::sync;

  constexpr auto vaultPath = "/v1/vault";
  constexpr auto devicesPath = "/v1/devices";
  constexpr auto accountsPath = "/v1/accounts";
  constexpr auto pairingPath = "/v1/pairing";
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

    explicit WipedBytes(QByteArray bytes) : data{std::move(bytes)}
    {
    }

    // ---------------------------------------------------------------------------------------------

    ~WipedBytes()
    {
      crypto::wipe(data.data(), static_cast<std::size_t>(data.size()));
    }

    WipedBytes(const WipedBytes&) = delete;
    WipedBytes(WipedBytes&&) = delete;
    auto operator=(const WipedBytes&) -> WipedBytes& = delete;
    auto operator=(WipedBytes&&) -> WipedBytes& = delete;
  };

  // -----------------------------------------------------------------------------------------------

  auto bytesOf(QByteArrayView text) -> std::span<const std::byte>
  {
    return std::as_bytes(std::span{text.data(), static_cast<std::size_t>(text.size())});
  }

  // -----------------------------------------------------------------------------------------------

  auto asView(QByteArrayView text) -> std::string_view
  {
    return {text.data(), static_cast<std::size_t>(text.size())};
  }

  // -----------------------------------------------------------------------------------------------

  auto validOriginParts(const QUrl& url) -> bool
  {
    if (!url.isValid())
    {
      return false;
    }
    const auto host = url.host();
    if (host.isEmpty())
    {
      return false;
    }

    const auto authority = url.authority();
    if (authority.contains(QLatin1Char('@')))
    {
      return false;
    }
    const bool query = url.hasQuery();
    if (query || url.hasFragment())
    {
      return false;
    }

    const auto path = url.path();
    return path.isEmpty() || path == QStringLiteral("/");
  }

  // -----------------------------------------------------------------------------------------------

  auto validOrigin(const QUrl& url) -> bool
  {
    if (!validOriginParts(url))
    {
      return false;
    }
    if (url.scheme() == QStringLiteral("https"))
    {
      return true;
    }
    const auto host = url.host();
    if (!EPM_SYNC_TEST_PROFILE || url.scheme() != QStringLiteral("http"))
    {
      return false;
    }

    return host == QStringLiteral("127.0.0.1") || host == QStringLiteral("localhost") ||
           host.endsWith(QStringLiteral(".localhost"));
  }

  // -----------------------------------------------------------------------------------------------

  auto jsonBody(const QJsonObject& object) -> QByteArray
  {
    return QJsonDocument{object}.toJson(QJsonDocument::Compact);
  }

  // -----------------------------------------------------------------------------------------------

  auto validId(QByteArrayView id) -> bool
  {
    const auto isHex = [](char ch) -> bool
    { return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f'); };
    const auto size = id.size();
    return size == idSize && std::ranges::all_of(id, isHex);
  }

  // -----------------------------------------------------------------------------------------------

  auto validIds(QByteArrayView account, QByteArrayView device) -> bool
  {
    const bool validAccount = validId(account);
    return validAccount && validId(device);
  }

  // -----------------------------------------------------------------------------------------------

  auto decodeIdentity(QByteArrayView data) -> std::optional<Identity>
  {
    const auto size = data.size();
    if (size != stateSize || !data.startsWith("EPS1"))
    {
      return std::nullopt;
    }
    const auto account = data.sliced(4, idSize);
    const auto device = data.sliced(4 + idSize, idSize);
    auto secret = crypto::SecretBuffer::allocate(crypto::sign_secret_size);

    if (!secret || !validIds(account, device))
    {
      return std::nullopt;
    }
    const auto key = data.sliced(4 + 2 * idSize, crypto::sign_secret_size);
    const auto storage = secret->bytes();
    std::ranges::copy(bytesOf(key), storage.begin());

    const auto* fields = key.end();
    const auto revision = qFromBigEndian<quint64>(fields);
    const auto time = qFromBigEndian<qint64>(fields + 8);
    if (time < 1 || revision > static_cast<quint64>(std::numeric_limits<qint64>::max()))
    {
      return std::nullopt;
    }
    return Identity{std::move(*secret), account.toByteArray(), device.toByteArray(), revision, time,
                    QByteArray(fields + 16, fingerprintSize)};
  }

  // -----------------------------------------------------------------------------------------------

  auto writeState(QSaveFile& file, const QByteArray& sealed) -> bool
  {
    if (!file.open(QIODevice::WriteOnly))
    {
      return false;
    }
    const auto written = file.write(sealed);
    const bool complete = written == sealed.size();
    return complete && file.commit();
  }

  // -----------------------------------------------------------------------------------------------

  auto serverTime(const SyncClient::Response& response) -> qint64
  {
    const auto stamp = response.headers.value("x-epm-server-time");
    if (!stamp.isEmpty())
    {
      bool ok = false;
      const qint64 seconds = stamp.toLongLong(&ok);
      return ok ? seconds : 0;
    }

    const auto date =
        QDateTime::fromString(QString::fromLatin1(response.headers.value("date")), Qt::RFC2822Date);
    const bool valid = date.isValid();
    return valid ? date.toSecsSinceEpoch() : 0;
  }

  // -----------------------------------------------------------------------------------------------

  auto clocksAgree(qint64 now, qint64 remote) -> bool
  {
    if (now <= 0)
    {
      return false;
    }
    const auto latest = std::max(now, remote);
    return latest - std::min(now, remote) <= sync::max_clock_skew_seconds;
  }

  // -----------------------------------------------------------------------------------------------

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

  // -----------------------------------------------------------------------------------------------

  auto jsonLatin1(const QJsonValue& value) -> QByteArray
  {
    const auto text = value.toString();
    return text.toLatin1();
  }

  // -----------------------------------------------------------------------------------------------

  auto vaultOf(const QJsonValue& value) -> QByteArray
  {
    const auto base64 = jsonLatin1(value);
    auto blob = QByteArray::fromBase64Encoding(base64, QByteArray::AbortOnBase64DecodingErrors);
    if (!blob || blob.decoded.size() > static_cast<qsizetype>(sync::max_blob_bytes))
    {
      return {};
    }
    return std::move(blob.decoded);
  }

  // -----------------------------------------------------------------------------------------------

  auto requiresMfa(int status, const QJsonValue& data) -> bool
  {
    return status == 403 && data[QStringLiteral("error")].toString() == QStringLiteral("mfa");
  }

  // -----------------------------------------------------------------------------------------------

  auto serverError(int status, const QJsonValue& data, bool localChangePending = false) -> QString
  {
    const auto error = data[QStringLiteral("error")].toString();
    if (status == 503 && error == QStringLiteral("busy"))
    {
      if (localChangePending)
      {
        return SyncClient::tr("The sync server is busy. Your change is saved on this device "
                              "and will sync later.");
      }
      return SyncClient::tr("The sync server is busy. Try again later.");
    }

    if ((status == 401 || status == 403) && error == QStringLiteral("mfa"))
    {
      return SyncClient::tr("Authenticator setup or verification is required.");
    }
    if (status == 401 && error == QStringLiteral("device"))
    {
      return SyncClient::tr("This device is no longer registered, "
                            "or the sync account was deleted.");
    }
    if (status == 401 && error == QStringLiteral("clock"))
    {
      return SyncClient::tr("Your clock is wrong; sync is paused.");
    }

    if (status == 404 && error == QStringLiteral("account"))
    {
      return SyncClient::tr("The sync account no longer exists.");
    }
    const auto format = SyncClient::tr("The sync server rejected the request (HTTP %1).");
    return format.arg(status);
  }

  // -----------------------------------------------------------------------------------------------

  auto validCommandResponse(const QJsonValue& data, int expected, const QString& field) -> bool
  {
    if (!field.isEmpty())
    {
      const auto value = data[field].toString();
      return !value.isEmpty();
    }
    return expected != 200 || data.isArray();
  }

  // -----------------------------------------------------------------------------------------------

  auto missingVault(int status, quint64 known, const QJsonValue& data) -> bool
  {
    return status == 404 && known == 0 &&
           data[QStringLiteral("error")].toString() == QStringLiteral("vault");
  }

  // -----------------------------------------------------------------------------------------------

  auto responseData(const QByteArray& body) -> QJsonValue
  {
    const auto json = QJsonDocument::fromJson(body);
    if (json.isArray())
    {
      return QJsonValue{json.array()};
    }
    return QJsonValue{json.object()};
  }

  // -----------------------------------------------------------------------------------------------

  auto wireRequest(const QUrl& origin, const SyncClient::Request& request) -> QNetworkRequest
  {
    QUrl url = origin;
    url.setPath(QString::fromLatin1(request.path));
    QNetworkRequest wire{url};
    wire.setTransferTimeout(30'000);
    wire.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                      QNetworkRequest::ManualRedirectPolicy);

    wire.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    wire.setAttribute(QNetworkRequest::CacheSaveControlAttribute, false);
    wire.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    wire.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    wire.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));

    for (auto it = request.headers.cbegin(); it != request.headers.cend(); ++it)
    {
      wire.setRawHeader(it.key(), it.value());
    }
    return wire;
  }

  // -----------------------------------------------------------------------------------------------

  auto finishNetworkRequest(QNetworkReply& response, const SyncClient::Reply& reply) -> void
  {
    response.deleteLater();
    const auto statusCode = response.attribute(QNetworkRequest::HttpStatusCodeAttribute);
    const auto status = statusCode.toInt();
    const auto error = response.error();

    if (response.bytesAvailable() > maxReply ||
        (error != QNetworkReply::NoError && (error < 200 || (error >= 300 && error < 400))) ||
        (status >= 300 && status < 400))
    {
      reply({});
      return;
    }

    SyncClient::Response result{status, {}, response.readAll()};
    result.headers.insert("date", response.rawHeader("Date"));
    result.headers.insert("x-epm-server-time", response.rawHeader("X-EPM-Server-Time"));
    reply(std::move(result));
  }

  // -----------------------------------------------------------------------------------------------

  auto sendNetworkRequest(QNetworkAccessManager& network, const QUrl& origin,
                           SyncClient::Request&& request, SyncClient::Reply&& reply) -> void
  {
    const WipedBytes body{std::move(request.body)};
    if (!validOrigin(origin))
    {
      reply({});
      return;
    }
    const auto wire = wireRequest(origin, request);
    auto* response = network.sendCustomRequest(wire, request.method, body.data);

    response->setReadBufferSize(maxReply + 1);
    QObject::connect(response, &QNetworkReply::readyRead, response,
                     [response]() -> void
                     {
                       if (response->bytesAvailable() > maxReply)
                       {
                         response->abort();
                       }
                     });

    QObject::connect(response, &QNetworkReply::finished, response,
                     [response, reply = std::move(reply)]() -> void
                     { finishNetworkRequest(*response, reply); });
  }
}

// -------------------------------------------------------------------------------------------------

struct SyncClient::State
{
  using Handler = std::function<void(int, const QJsonValue&)>;
  using Client = QPointer<SyncClient>;

  struct PendingRequest
  {
    Request request;
    Handler handler;
  };

  struct PendingResponse
  {
    Handler handler;
    Response response;
  };

  struct VaultFetch
  {
    quint64 known;
    int retries;
    bool incremental;
    bool full;
  };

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
  QTimer uploadTimer;
  Qt::ConnectionType dispatchConnection = Qt::QueuedConnection;
  std::optional<qint64> lastSyncAttempt;
  quint64 operation = 0;
  bool busy = false;
  bool scheduled = false;
  bool requested = false;
  bool localDirty = false;
  bool matchesSyncedBase = false;
  bool adopting = false;
  bool mfaRequired = false;

  State(SyncClient& client, Session& vault, Transport wire, QUrl origin, Clock time);

  auto notify() -> void;
  auto onSessionChanged() -> void;
  auto checkSyncedBase() -> void;
  auto onVaultSaved() -> void;
  auto hasDeferredSave() const -> bool;
  auto load() -> void;
  auto persist(const Identity& key) -> bool;
  auto rememberRevision(quint64 revision, QByteArray fingerprint) -> bool;
  auto clearLocal() -> bool;
  auto schedule() -> void;
  auto runScheduledSync() -> void;
  auto start(Done& done, bool needsIdentity) -> bool;
  auto reject(QString message, Done done = {}) -> void;
  auto finish(int status, QString message = {}, QJsonValue data = {}) -> void;
  auto send(Identity& key, QByteArray method, QByteArray path, QByteArray body, Handler handler)
      -> void;
  auto queueRequest(Request&& request, Handler&& handler) -> void;
  auto dispatch(const Client& self, quint64 token, Request&& request, Handler&& handler) -> void;
  static auto queueResponse(const Client& self, quint64 token, Handler&& handler, Response&& reply)
      -> void;
  static auto receiveResponse(const Client& self, quint64 token, const Handler& handler,
                              Response&& response) -> void;

  auto command(QByteArray method, QByteArray path, QByteArray body, int expected, Done done,
               QString field = {}, bool clear = false, bool syncAfter = false) -> void;
  auto completeCommand(int status, const QJsonValue& data, int expected, const QString& field,
                       bool clear, bool syncAfter, bool pairing) -> void;
  auto registrationBlocked(bool join) const -> bool;
  auto registerDevice(QByteArray path, QJsonObject body, bool join, Done done) -> void;
  auto completeRegistration(int status, const QJsonValue& data, bool join) -> void;
  auto downloadJoin() -> void;
  auto completeJoin(int status, const QJsonValue& data) -> void;
  auto rollbackJoin() -> void;
  auto adoptJoinedVault() -> void;

  auto fetchVault(int retries, bool full = false) -> void;
  auto uploadLocalVault() -> void;
  auto completeFetch(int status, const QJsonValue& data, const VaultFetch& fetch) -> void;
  auto handleUnchangedVault(int status, int retries) -> void;
  auto reconcileVault(int status, quint64 base, QByteArrayView remote, const VaultFetch& fetch)
      -> void;
  auto uploadVault(quint64 base, Session::SyncSnapshot snapshot, int retries) -> void;
  auto completeUpload(int status, const QJsonValue& data, quint64 base, int retries,
                      const QByteArray& fingerprint) -> void;
};

// -------------------------------------------------------------------------------------------------

SyncClient::State::State(SyncClient& client, Session& vault, Transport wire, QUrl origin,
                         Clock time)
    : owner{client}, session{vault}, transport{std::move(wire)}, url{std::move(origin)},
      clock{std::move(time)},
      path{vault.vaultPath_ + QStringLiteral(".sync")}
{
  if (!clock)
  {
    clock = &QDateTime::currentSecsSinceEpoch;
  }
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::State::notify() -> void
{
  QMetaObject::invokeMethod(&owner, [this]() -> void { emit owner.changed(); },
                            Qt::QueuedConnection);
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::State::onSessionChanged() -> void
{
  if (adopting || !owner.available())
  {
    return;
  }
  requested = false;
  localDirty = false;
  matchesSyncedBase = false;
  uploadTimer.stop();
  identity.reset();

  if (busy || session.unlocked())
  {
    joining.reset();
    joinedBlob.clear();
  }

  if (session.unlocked())
  {
    load();
    checkSyncedBase();
    schedule();
  }
  if (busy)
  {
    finish(0, tr("Sync stopped because the vault session changed."));
    return;
  }
  notify();
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::State::checkSyncedBase() -> void
{
  localDirty = identity && session.syncFingerprint() != identity->fingerprint;
  const QByteArray unknownFingerprint(fingerprintSize, '\0');
  matchesSyncedBase = identity && !localDirty && identity->fingerprint != unknownFingerprint;
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::State::onVaultSaved() -> void
{
  localDirty = true;
  if (identity && !uploadTimer.isActive())
  {
    uploadTimer.start();
  }
  notify();
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::State::hasDeferredSave() const -> bool
{
  return requested || uploadTimer.isActive();
}

// -------------------------------------------------------------------------------------------------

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

  const bool opened = file.open(QIODevice::ReadOnly);
  if (!opened || file.size() > maxStateFile)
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
  auto decoded = decodeIdentity(state.data);
  if (!decoded)
  {
    failed();
    return;
  }

  identity.emplace(std::move(*decoded));
  error.clear();
}

// -------------------------------------------------------------------------------------------------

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
  return sealed && writeState(file, *sealed);
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::State::clearLocal() -> bool
{
  const bool exists = QFileInfo::exists(path);
  const bool removed = !exists || QFile::remove(path);
  if (removed)
  {
    requested = false;
    localDirty = false;
    matchesSyncedBase = false;
    uploadTimer.stop();

    identity.reset();
    joining.reset();
    joinedBlob.clear();
    mfaRequired = false;
  }

  return removed;
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::State::rememberRevision(quint64 revision, QByteArray fingerprint) -> bool
{
  matchesSyncedBase = false;
  const auto previousRevision = std::exchange(identity->revision, revision);
  auto previousFingerprint = std::exchange(identity->fingerprint, std::move(fingerprint));
  if (persist(*identity))
  {
    const QByteArray unknownFingerprint(fingerprintSize, '\0');
    matchesSyncedBase = identity->fingerprint != unknownFingerprint;
    return true;
  }

  identity->revision = previousRevision;
  identity->fingerprint = std::move(previousFingerprint);

  return false;
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::State::schedule() -> void
{
  if (!identity || !session.unlocked())
  {
    return;
  }
  requested = true;
  if (busy || scheduled || uploadTimer.isActive())
  {
    return;
  }
  scheduled = true;
  QMetaObject::invokeMethod(&owner, [this]() -> void { runScheduledSync(); }, Qt::QueuedConnection);
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::State::runScheduledSync() -> void
{
  scheduled = false;
  const bool delaying = uploadTimer.isActive();
  if (requested && !busy && !delaying && identity && session.unlocked())
  {
    owner.syncNow();
  }
}

// -------------------------------------------------------------------------------------------------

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

// -------------------------------------------------------------------------------------------------

auto SyncClient::State::reject(QString message, Done done) -> void
{
  error = message;
  notify();
  if (done)
  {
    done({0, std::move(message), {}});
  }
}

// -------------------------------------------------------------------------------------------------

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

// -------------------------------------------------------------------------------------------------

auto SyncClient::State::send(Identity& key, QByteArray method, QByteArray requestPath,
                             QByteArray body, Handler handler) -> void
{
  const qint64 now = clock();
  if (now < 1 || key.lastSent == std::numeric_limits<qint64>::max() ||
      (key.lastSent >= now && key.lastSent - now >= sync::max_clock_skew_seconds))
  {
    finish(0, tr("Your clock is wrong; sync is paused."));
    return;
  }
  const qint64 time = std::max(now, key.lastSent + 1);
  const auto signature = sync::sign_request(key.secret.bytes(), asView(method),
                                            asView(requestPath), time, bytesOf(body));

  if (!signature)
  {
    finish(0, tr("The sync request could not be signed."));
    return;
  }

  key.lastSent = time;
  Request request{std::move(method), std::move(requestPath), {}, std::move(body)};
  request.headers.insert("x-epm-time", QByteArray::number(time));
  request.headers.insert("x-epm-signature", QByteArray::fromStdString(*signature));

  if (!key.account.isEmpty())
  {
    request.headers.insert("x-epm-account", key.account);
    request.headers.insert("x-epm-device", key.device);
  }
  if (identity && &key == &*identity && !persist(key))
  {
    finish(0, tr("The encrypted sync state could not be saved."));
    return;
  }
  queueRequest(std::move(request), std::move(handler));
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::State::queueRequest(Request&& request, Handler&& handler) -> void
{
  const Client self{&owner};
  const auto token = operation;
  QMetaObject::invokeMethod(
      &owner,
      [this, self, token, pending = PendingRequest{std::move(request), std::move(handler)}]()
          mutable -> void
      { dispatch(self, token, std::move(pending.request), std::move(pending.handler)); },
      dispatchConnection);
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::State::dispatch(const Client& self, quint64 token, Request&& request,
                                 Handler&& handler) -> void
{
  if (token != operation)
  {
    return;
  }
  transport(url, std::move(request),
            [self, token, handler = std::move(handler)](Response response) mutable -> void
            { queueResponse(self, token, std::move(handler), std::move(response)); });
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::State::queueResponse(const Client& self, quint64 token, Handler&& handler,
                                      Response&& reply) -> void
{
  if (!self)
  {
    return;
  }
  QMetaObject::invokeMethod(
      self,
      [self, token, pending = PendingResponse{std::move(handler), std::move(reply)}]()
          mutable -> void
      { receiveResponse(self, token, pending.handler, std::move(pending.response)); },
      Qt::QueuedConnection);
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::State::receiveResponse(const Client& self, quint64 token, const Handler& handler,
                                        Response&& response) -> void
{
  WipedBytes body{std::move(response.body)};
  auto& state = *self->state_;
  if (token != state.operation)
  {
    return;
  }
  if (response.status == 0 || body.data.size() > maxReply)
  {
    state.finish(0, tr("Could not reach the sync server. Check your network connection."));
    return;
  }

  const auto now = state.clock();
  const auto remote = serverTime(response);
  if (remote <= 0)
  {
    state.finish(response.status, tr("The sync server did not provide a valid clock."));
    return;
  }
  if (!clocksAgree(now, remote))
  {
    state.finish(response.status, tr("Your clock is wrong; sync is paused."));
    return;
  }

  handler(response.status, responseData(body.data));
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::State::command(QByteArray method, QByteArray requestPath, QByteArray body,
                                int expected, Done done, QString field, bool clear,
                                bool syncAfter) -> void
{
  if (!start(done, true))
  {
    return;
  }
  const bool pairing = requestPath == pairingPath;
  send(*identity, std::move(method), std::move(requestPath), std::move(body),
       [this, expected, field = std::move(field), clear, syncAfter, pairing](
           int status, const QJsonValue& data) -> void
       { completeCommand(status, data, expected, field, clear, syncAfter, pairing); });
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::State::completeCommand(int status, const QJsonValue& data, int expected,
                                        const QString& field, bool clear, bool syncAfter,
                                        bool pairing) -> void
{
  if (status != expected)
  {
    mfaRequired = mfaRequired || (pairing && requiresMfa(status, data));
    finish(status, serverError(status, data), data);
    return;
  }
  if (!validCommandResponse(data, expected, field))
  {
    finish(status, tr("The sync server returned an invalid response."));
    return;
  }

  if (clear && !clearLocal())
  {
    finish(status, tr("The server removed the account or device, "
                      "but local sync state could not be removed."));
    return;
  }
  if (syncAfter)
  {
    mfaRequired = false;
    requested = true;
  }
  finish(status, {}, data);
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::State::registrationBlocked(bool join) const -> bool
{
  if (joining || identity || QFileInfo::exists(path))
  {
    return true;
  }
  const bool unlocked = session.unlocked();
  return join ? unlocked || session.vaultExists() : !unlocked;
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::State::registerDevice(QByteArray requestPath, QJsonObject body, bool join,
                                       Done done) -> void
{
  if (busy)
  {
    reject(tr("Another sync operation is in progress."), std::move(done));
    return;
  }
  if (registrationBlocked(join))
  {
    if (join)
    {
      reject(tr("Joining requires a device with no local vault or sync state."), std::move(done));
    }

    else
    {
      reject(tr("Creating a sync account requires an unlocked vault without sync state."),
             std::move(done));
    }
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

  const auto publicKey = crypto::to_base64(keys->public_key);
  body.insert(QStringLiteral("device_key"), QString::fromStdString(publicKey));
  registering.emplace();
  registering->secret = std::move(keys->secret);
  send(*registering, "POST", std::move(requestPath), jsonBody(body),
       [this, join](int status, const QJsonValue& data) -> void
       { completeRegistration(status, data, join); });
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::State::completeRegistration(int status, const QJsonValue& data, bool join) -> void
{
  if (status != 201)
  {
    finish(status, serverError(status, data), data);
    return;
  }
  registering->account = jsonLatin1(data[QStringLiteral("account")]);
  registering->device = jsonLatin1(data[QStringLiteral("device")]);
  if (!validIds(registering->account, registering->device))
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
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::State::downloadJoin() -> void
{
  send(*joining, "GET", vaultPath, {},
       [this](int status, const QJsonValue& data) -> void
       { completeJoin(status, data); });
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::State::completeJoin(int status, const QJsonValue& data) -> void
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
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::State::rollbackJoin() -> void
{
  if (session.rollbackJoinedVault())
  {
    reject(SyncClient::tr("The encrypted sync state could not be saved. "
                          "Try unlocking the download again."));
    return;
  }
  reject(SyncClient::tr("The encrypted sync state could not be saved "
                        "or the downloaded vault removed."));
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::State::adoptJoinedVault() -> void
{
  identity.emplace(std::move(*joining));
  joining.reset();
  joinedBlob.clear();
  adopting = true;
  session.afterUnlock();
  adopting = false;

  if (!session.unlocked())
  {
    identity.reset();
  }
  checkSyncedBase();
  error.clear();
  notify();
  schedule();
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::State::fetchVault(int retries, bool full) -> void
{
  const auto known = identity->revision;
  const bool incremental = known != 0 && !full;
  const auto getPath = incremental ? QByteArray{"/v1/vault/since/"} + QByteArray::number(known)
                                   : QByteArray{vaultPath};
  const VaultFetch fetch{known, retries, incremental, full};
  send(*identity, "GET", getPath, {},
       [this, fetch](int status, const QJsonValue& data) -> void
       { completeFetch(status, data, fetch); });
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::State::handleUnchangedVault(int status, int retries) -> void
{
  if (session.syncFingerprint() == identity->fingerprint)
  {
    localDirty = false;
    finish(status);
  }
  else if (uploadTimer.isActive())
  {
    finish(status);
  }
  else
  {
    localDirty = true;
    fetchVault(retries, true);
  }
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::State::completeFetch(int status, const QJsonValue& data, const VaultFetch& fetch)
    -> void
{
  if (status == 204 && fetch.incremental)
  {
    handleUnchangedVault(status, fetch.retries);
    return;
  }

  quint64 base = fetch.known;
  QByteArray remote;
  if (status == 200)
  {
    const auto revision = revisionOf(data[QStringLiteral("revision")]);
    remote = vaultOf(data[QStringLiteral("blob")]);

    if (!revision || *revision < base || (fetch.incremental && *revision == base) ||
        remote.isEmpty())
    {
      finish(status, tr("The sync server returned an invalid vault or revision."));
      return;
    }
    base = *revision;
  }
  else if (!missingVault(status, base, data))
  {
    finish(status, serverError(status, data, localDirty));
    return;
  }

  reconcileVault(status, base, remote, fetch);
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::State::reconcileVault(int status, quint64 base, QByteArrayView remote,
                                       const VaultFetch& fetch) -> void
{
  matchesSyncedBase = false;
  const auto token = operation;
  auto snapshot = session.syncSnapshot(remote, fetch.full);
  if (token != operation)
  {
    return;
  }
  if (!snapshot)
  {
    finish(status, snapshot.error());
    return;
  }

  if (snapshot->matchesRemote && !fetch.full)
  {
    if (!rememberRevision(base, std::move(snapshot->fingerprint)))
    {
      finish(status, tr("The encrypted sync state could not be saved."));
      return;
    }

    localDirty = hasDeferredSave();
    finish(status);
    return;
  }
  if (base > identity->revision && !rememberRevision(base, QByteArray(fingerprintSize, '\0')))
  {
    finish(status, tr("The encrypted sync state could not be saved."));
    return;
  }

  if (uploadTimer.isActive())
  {
    finish(status);
    return;
  }
  uploadVault(base, std::move(*snapshot), fetch.retries);
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::State::uploadLocalVault() -> void
{
  auto snapshot = session.syncSnapshot({}, false);
  if (!snapshot)
  {
    finish(0, snapshot.error());
    return;
  }
  uploadVault(identity->revision, std::move(*snapshot), conflictRetries);
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::State::uploadVault(quint64 base, Session::SyncSnapshot snapshot, int retries)
    -> void
{
  if (snapshot.blob.size() > static_cast<qsizetype>(sync::max_blob_bytes))
  {
    finish(0, tr("The vault is too large to sync."));
    return;
  }
  const QJsonObject body{{QStringLiteral("base"), static_cast<qint64>(base)},
                         {QStringLiteral("blob"), QString::fromLatin1(snapshot.blob.toBase64())}};

  send(*identity, "PUT", vaultPath, jsonBody(body),
       [this, base, retries, fingerprint = std::move(snapshot.fingerprint)](
           int status, const QJsonValue& data) -> void
       { completeUpload(status, data, base, retries, fingerprint); });
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::State::completeUpload(int status, const QJsonValue& data, quint64 base,
                                       int retries, const QByteArray& fingerprint) -> void
{
  if (status == 409)
  {
    matchesSyncedBase = false;
    if (retries > 0)
    {
      fetchVault(retries - 1);
      return;
    }
  }

  if (status != 200)
  {
    mfaRequired = mfaRequired || requiresMfa(status, data);
    finish(status, serverError(status, data, true), data);
    return;
  }

  const auto revision = revisionOf(data[QStringLiteral("revision")]);
  if (!revision || *revision != base + 1)
  {
    finish(status, tr("The sync server returned an invalid vault revision."));
    return;
  }

  mfaRequired = false;
  if (!rememberRevision(*revision, fingerprint))
  {
    finish(status, tr("The encrypted sync state could not be saved."));
    return;
  }
  localDirty = hasDeferredSave();
  finish(status);
}

// -------------------------------------------------------------------------------------------------

SyncClient::SyncClient(Session& session, Transport transport, QUrl baseUrl, Clock clock,
                       int uploadDelayMs)
    : state_{std::make_unique<State>(*this, session, std::move(transport), std::move(baseUrl),
                                     std::move(clock))}
{
  state_->uploadTimer.setSingleShot(true);
  state_->uploadTimer.setTimerType(Qt::PreciseTimer);
  state_->uploadTimer.setInterval(uploadDelayMs);
  connect(&state_->uploadTimer, &QTimer::timeout, this, [this]() -> void { state_->schedule(); });

  connect(&session, &Session::unlockedChanged, this,
          [this]() -> void { state_->onSessionChanged(); });
  connect(&session, &Session::vaultSaved, this,
          [this]() -> void { state_->onVaultSaved(); });
  state_->onSessionChanged();
}

// -------------------------------------------------------------------------------------------------

SyncClient::~SyncClient() = default;

// -------------------------------------------------------------------------------------------------

auto SyncClient::configuredUrl() -> QUrl
{
  QString value = QStringLiteral(EPM_SYNC_BASE_URL);
  if (EPM_SYNC_TEST_PROFILE && qEnvironmentVariableIsSet("EPM_SYNC_BASE_URL"))
  {
    value = qEnvironmentVariable("EPM_SYNC_BASE_URL");
  }
  return QUrl{value, QUrl::StrictMode};
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::networkTransport(QNetworkAccessManager& network) -> Transport
{
  return [&network](const QUrl& origin, Request request, Reply reply) -> void
  { sendNetworkRequest(network, origin, std::move(request), std::move(reply)); };
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::available() const -> bool
{
  return state_->transport && validOrigin(state_->url);
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::configured() const -> bool
{
  const bool supported = available();
  return supported && (state_->identity || QFileInfo::exists(state_->path));
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::busy() const -> bool
{
  return state_->busy;
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::mfaRequired() const -> bool
{
  return state_->mfaRequired;
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::deviceId() const -> QString
{
  return state_->identity ? QString::fromLatin1(state_->identity->device) : QString{};
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::hasRemoteVault() const -> bool
{
  return state_->identity && state_->identity->revision > 0;
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::synced() const -> bool
{
  return !state_->localDirty && hasRemoteVault();
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::pendingJoin() const -> bool
{
  return state_->joining.has_value();
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::joinReady() const -> bool
{
  return !state_->joinedBlob.isEmpty();
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::error() const -> QString
{
  return state_->error;
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::createAccount(const QString& invite, Done done) -> void
{
  state_->registerDevice(accountsPath, {{QStringLiteral("invite"), invite}}, false,
                          std::move(done));
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::beginMfa(Done done) -> void
{
  state_->command("POST", "/v1/mfa", {}, 201, std::move(done), QStringLiteral("secret"));
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::beginMfa(Factor factor, const QString& code, Done done) -> void
{
  const auto field = factor == Factor::Totp ? QStringLiteral("code") : QStringLiteral("recovery");
  state_->command("POST", "/v1/mfa", jsonBody({{field, code}}), 201, std::move(done),
                  QStringLiteral("secret"));
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::confirmMfa(const QString& totp, Done done) -> void
{
  state_->command("POST", "/v1/mfa/confirm", jsonBody({{QStringLiteral("code"), totp}}), 200,
                  std::move(done), QStringLiteral("recovery"), false, true);
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::pairingCode(Done done) -> void
{
  if (state_->localDirty && hasRemoteVault())
  {
    syncNow([this, done = std::move(done)](Result result) mutable -> void
    {
      completePairingSync(std::move(result), std::move(done));
    });
    return;
  }
  state_->command("POST", pairingPath, {}, 201, std::move(done), QStringLiteral("code"));
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::completePairingSync(Result result, Done done) -> void
{
  if (result.error.isEmpty())
  {
    pairingCode(std::move(done));
  }
  else if (done)
  {
    done(std::move(result));
  }
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::join(const QString& pairing, Factor factor, const QString& code, Done done) -> void
{
  const auto field = factor == Factor::Totp ? QStringLiteral("totp") : QStringLiteral("recovery");
  state_->registerDevice(devicesPath, {{QStringLiteral("code"), pairing}, {field, code}}, true,
                          std::move(done));
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::resumeJoin(Done done) -> void
{
  const bool pending = pendingJoin();
  const bool noVault = pending && !state_->session.vaultExists();
  if (!noVault || state_->session.unlocked())
  {
    state_->reject(tr("There is no pending join without a local vault."), std::move(done));
    return;
  }
  if (state_->start(done, false))
  {
    state_->downloadJoin();
  }
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::unlockJoinedVault(const QString& password) -> bool
{
  const bool ready = joinReady();
  if (!ready || busy())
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
    state_->rollbackJoin();
    return false;
  }

  state_->adoptJoinedVault();
  return true;
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::syncNow(Done done) -> void
{
  if (state_->start(done, true))
  {
    state_->uploadTimer.stop();
    state_->requested = false;
    state_->lastSyncAttempt = std::max(qint64{0}, state_->clock());

    if (state_->localDirty && state_->matchesSyncedBase)
    {
      state_->uploadLocalVault();
    }
    else
    {
      state_->fetchVault(conflictRetries);
    }
  }
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::listDevices(Done done) -> void
{
  state_->command("GET", devicesPath, {}, 200, std::move(done));
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::removeDevice(const QString& id, Done done) -> void
{
  const auto device = id.toLatin1();
  if (!validId(device))
  {
    state_->reject(tr("The device ID is invalid."), std::move(done));
    return;
  }
  const bool self = state_->identity && state_->identity->device == device;
  state_->command("DELETE", QByteArray{devicesPath} + '/' + device, {}, 204, std::move(done),
                  {}, self);
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::deleteAccount(Done done) -> void
{
  state_->command("DELETE", accountsPath, {}, 204, std::move(done), {}, true);
}

// -------------------------------------------------------------------------------------------------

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

// -------------------------------------------------------------------------------------------------

auto SyncClient::applicationActivated() -> void
{
  const bool delaying = state_->uploadTimer.isActive();
  const bool unlocked = state_->session.unlocked();
  if (!busy() && !delaying && state_->identity && unlocked)
  {
    const auto now = state_->clock();
    const auto last = state_->lastSyncAttempt;
    if (state_->localDirty || !last || (now >= *last && now - *last >= activationInterval))
    {
      state_->schedule();
    }
  }
}

// -------------------------------------------------------------------------------------------------

auto SyncClient::applicationDeactivated() -> void
{
  const bool unlocked = state_->session.unlocked();
  if (!state_->localDirty || !state_->identity || !unlocked)
  {
    return;
  }
  if (!busy())
  {
    const QScopedValueRollback immediate{state_->dispatchConnection, Qt::DirectConnection};
    syncNow();
    return;
  }

  if (state_->uploadTimer.isActive())
  {
    state_->uploadTimer.stop();
    state_->requested = true;
  }
}

// -------------------------------------------------------------------------------------------------
