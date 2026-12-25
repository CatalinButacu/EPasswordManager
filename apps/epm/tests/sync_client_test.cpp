#include <epm/app/session.hpp>
#include <epm/app/sync_client.hpp>
#include <epm/app/sync_view.hpp>

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QEvent>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageAuthenticationCode>
#include <QNetworkAccessManager>
#include <QTemporaryDir>
#include <QTimer>
#include <QtEndian>
#include <algorithm>
#include <cstddef>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <utility>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

import epm.crypto;
import epm.sync;

using epm::app::Session;
using epm::app::SyncClient;
using epm::app::SyncView;

// -------------------------------------------------------------------------------------------------

namespace
{
  namespace sync = epm::sync;
  namespace crypto = epm::crypto;
  const QString password = QStringLiteral("correct-horse-staple-7");
  const QString invite = QStringLiteral("AAAA-AAAA-AAAA-AAAA-AAAA-AAAA-AA");
  const QUrl origin{QStringLiteral("https://sync.invalid")};

  auto rowCount(const Session& vault) -> int
  {
    const auto* entries = vault.entries();
    return entries->rowCount();
  }

  // -----------------------------------------------------------------------------------------------

  auto entryId(const Session& vault, int row) -> QString
  {
    const auto* model = vault.entries();
    const auto id = model->data(model->index(row, 0), epm::app::EntryModel::EntryIdRole);
    return id.toString();
  }

  // -----------------------------------------------------------------------------------------------

  auto entryTitle(const Session& vault, int row) -> QVariant
  {
    const auto entry = vault.entry(entryId(vault, row));
    return entry.value(QStringLiteral("title"));
  }

  // -----------------------------------------------------------------------------------------------

  auto noError(const SyncClient& client) -> bool
  {
    const auto error = client.error();
    return error.isEmpty();
  }

  // -----------------------------------------------------------------------------------------------

  auto requestTime(const SyncClient::Request& request) -> qint64
  {
    const auto time = request.headers.value("x-epm-time");
    return time.toLongLong();
  }

  // -----------------------------------------------------------------------------------------------

  auto base32Digit(const QByteArray& alphabet, char ch) -> unsigned int
  {
    const auto digit = alphabet.indexOf(ch);
    REQUIRE(digit >= 0);
    return static_cast<unsigned int>(digit);
  }

  // -----------------------------------------------------------------------------------------------

  auto decodeSecret(const QJsonValue& value) -> sync::TotpSecret
  {
    const auto text = value.toString();
    const auto encoded = text.toLatin1();
    REQUIRE(encoded.size() == 32);
    const QByteArray alphabet{"ABCDEFGHIJKLMNOPQRSTUVWXYZ234567"};
    sync::TotpSecret secret{};
    unsigned int buffer = 0;
    qsizetype index = 0;
    int bits = 0;

    for (const auto ch : encoded)
    {
      buffer = (buffer << 5) | base32Digit(alphabet, ch);
      bits += 5;

      if (bits >= 8)
      {
        bits -= 8;
        const auto byte = static_cast<std::byte>((buffer >> bits) & 255u);
        secret.at(static_cast<std::size_t>(index++)) = byte;
      }
    }
    return secret;
  }

  struct LiveDevice
  {
    QTemporaryDir folder;
    Session vault{folder.filePath(QStringLiteral("vault.epmv")), 1, 32};
    QNetworkAccessManager network;
    SyncClient client;

    explicit LiveDevice(const QUrl& url) : client{vault, SyncClient::networkTransport(network), url}
    {
      REQUIRE(folder.isValid());
      INFO("Use an HTTPS origin, or a loopback HTTP origin with the test profile.");
      REQUIRE(client.available());
    }
  };

  using LiveOperation = std::function<void(SyncClient::Done)>;
  using WaitCondition = std::function<bool()>;

  auto liveWait(const char* action, const WaitCondition& complete) -> void
  {
    if (complete())
    {
      return;
    }
    QEventLoop loop;
    QTimer poll;
    QTimer deadline;
    deadline.setSingleShot(true);
    QObject::connect(&deadline, &QTimer::timeout, &loop, &QEventLoop::quit);

    QObject::connect(&poll, &QTimer::timeout, &loop, [&]() -> void
    {
      if (complete())
      {
        loop.quit();
      }
    });

    deadline.start(45000);
    poll.start(20);
    loop.exec();
    INFO("Timed out waiting for " << action);
    REQUIRE(complete());
  }

  // -----------------------------------------------------------------------------------------------

  auto liveCall(const char* action, const LiveOperation& request, bool accepted = true)
      -> SyncClient::Result
  {
    auto result = std::make_shared<std::optional<SyncClient::Result>>();
    request([result](SyncClient::Result reply) -> void { result->emplace(std::move(reply)); });
    liveWait(action, [&]() -> bool { return result->has_value(); });

    auto& reply = result->value();
    INFO(action << " (HTTP " << reply.status << "): " << reply.error.toStdString());
    REQUIRE(reply.error.isEmpty() == accepted);
    return std::move(reply);
  }

  // -----------------------------------------------------------------------------------------------

  auto totpStep(qint64 secondsAgo = 0) -> qint64
  {
    return (QDateTime::currentSecsSinceEpoch() - secondsAgo) / 30;
  }

  // -----------------------------------------------------------------------------------------------

  auto liveTotp(const sync::TotpSecret& secret, qint64 step) -> QString
  {
    const auto counter = qToBigEndian(static_cast<quint64>(step));
    const QByteArrayView message{reinterpret_cast<const char*>(&counter), sizeof(counter)};
    const QByteArrayView key{reinterpret_cast<const char*>(secret.data()),
                             static_cast<qsizetype>(secret.size())};
    const auto digest = QMessageAuthenticationCode::hash(message, key, QCryptographicHash::Sha1);
    const auto offset = static_cast<unsigned char>(digest.back()) & 0x0fu;
    const auto binary = qFromBigEndian<quint32>(digest.constData() + offset) & 0x7fffffffu;
    return QStringLiteral("%1").arg(binary % 1000000u, 6, 10, QLatin1Char('0'));
  }

  // -----------------------------------------------------------------------------------------------

  auto syncLiveVault(SyncClient& client, const char* action) -> void
  {
    liveWait("the automatic sync to finish", [&]() -> bool { return !client.busy(); });
    liveCall(action, [&](SyncClient::Done done) -> void { client.syncNow(std::move(done)); });
  }

  // -----------------------------------------------------------------------------------------------

  auto liveTitle(const Session& vault, const QString& id) -> QVariant
  {
    const auto entry = vault.entry(id);
    return entry.value(QStringLiteral("title"));
  }

  // -----------------------------------------------------------------------------------------------

  auto joinLiveVault(LiveDevice& first, LiveDevice& second, const QString& registrationInvite)
      -> void
  {
    INFO("Create the first vault, enroll its authenticator and join from the second device");
    REQUIRE(first.vault.create(password, password));
    liveCall("create account", [&](SyncClient::Done done) -> void
    { first.client.createAccount(registrationInvite, std::move(done)); });
    const auto setup = liveCall("begin MFA", [&](SyncClient::Done done) -> void
    { first.client.beginMfa(std::move(done)); });
    const auto secret = decodeSecret(setup.data[QStringLiteral("secret")]);

    const auto usedStep = totpStep();
    const auto code = liveTotp(secret, usedStep);
    liveCall("confirm MFA", [&](SyncClient::Done done) -> void
    { first.client.confirmMfa(code, std::move(done)); });
    REQUIRE(first.vault.saveEntry({}, QStringLiteral("First entry"), {}, {}, {}, {}));
    REQUIRE(first.vault.saveEntry({}, QStringLiteral("Second entry"), {}, {}, {}, {}));
    syncLiveVault(first.client, "upload the initial vault");
    REQUIRE(first.client.synced());

    const auto pair = liveCall("get pairing code", [&](SyncClient::Done done) -> void
    { first.client.pairingCode(std::move(done)); });
    const auto pairing = pair.data[QStringLiteral("code")].toString();
    liveWait("the next authenticator time step", [&]() -> bool { return totpStep(1) > usedStep; });
    const auto joinCode = liveTotp(secret, totpStep());
    liveCall("register the second device and download", [&](SyncClient::Done done) -> void
    { second.client.join(pairing, SyncClient::Factor::Totp, joinCode, std::move(done)); });

    REQUIRE(second.client.unlockJoinedVault(password));
    REQUIRE(rowCount(second.vault) == 2);
    const auto initialId = entryId(first.vault, 0);
    const auto initialTitle = liveTitle(first.vault, initialId);
    REQUIRE(liveTitle(second.vault, initialId) == initialTitle);

    syncLiveVault(second.client, "sync after joining");
  }

  // -----------------------------------------------------------------------------------------------

  auto mergeLiveEdits(LiveDevice& first, LiveDevice& second) -> void
  {
    const auto before = QDateTime::currentSecsSinceEpoch();
    liveWait("a newer vault edit timestamp",
             [&]() -> bool { return QDateTime::currentSecsSinceEpoch() > before; });

    const auto firstId = entryId(first.vault, 0);
    const auto secondId = entryId(first.vault, 1);
    const auto firstEdit = QStringLiteral("First entry edited on A");
    const auto secondEdit = QStringLiteral("Second entry edited on B");
    REQUIRE(first.vault.saveEntry(firstId, firstEdit, {}, {}, {}, {}));
    syncLiveVault(first.client, "upload device A's edit");
    REQUIRE(second.vault.saveEntry(secondId, secondEdit, {}, {}, {}, {}));
    syncLiveVault(second.client, "merge and upload device B's edit");

    syncLiveVault(first.client, "fetch both edits on device A");
    CHECK(rowCount(first.vault) == 2);
    CHECK(rowCount(second.vault) == 2);
    CHECK(liveTitle(first.vault, firstId) == firstEdit);
    CHECK(liveTitle(first.vault, secondId) == secondEdit);
    CHECK(liveTitle(second.vault, firstId) == firstEdit);
    CHECK(liveTitle(second.vault, secondId) == secondEdit);
  }

  // -----------------------------------------------------------------------------------------------

  auto removeLiveDevice(LiveDevice& first, LiveDevice& second) -> void
  {
    const auto device = second.client.deviceId();
    liveCall("remove device B", [&](SyncClient::Done done) -> void
    { first.client.removeDevice(device, std::move(done)); });
    const auto rejected = liveCall("sync the removed device", [&](SyncClient::Done done) -> void
    { second.client.syncNow(std::move(done)); }, false);
    CHECK(rejected.status == 401);
    CHECK(rejected.error == QStringLiteral("This device is no longer registered, "
                                           "or the sync account was deleted."));

    liveCall("delete the sync account", [&](SyncClient::Done done) -> void
    { first.client.deleteAccount(std::move(done)); });
    CHECK_FALSE(first.client.configured());
  }

  struct Fixture
  {
    using MfaSetup = std::pair<sync::TotpSecret, QString>;

    int argc = 1;
    char name[5] = "test";
    char* argv[2] = {name, nullptr};
    QCoreApplication app{argc, argv};
    QTemporaryDir folder;
    sync::MemoryStore store;
    qint64 now = 1700000040;
    qint64 skew = 0;

    struct Call
    {
      SyncClient::Request request;
      SyncClient::Reply reply;
    };
    std::deque<Call> calls;

    struct Device
    {
      QString path;
      Session vault;
      SyncClient client;

      Device(Fixture& fixture, const QString& name, int uploadDelayMs = 0)
          : path{fixture.folder.filePath(name)}, vault{path, 1, 32},
            client{vault, fixture.transport(), origin, [&fixture]() -> qint64
                   {
                     return fixture.now;
                   }, uploadDelayMs}
      {
      }
    };

    Fixture()
    {
      REQUIRE(folder.isValid());
      constexpr std::string_view code = "AAAAAAAAAAAAAAAAAAAAAAAAAA";
      store.add_invite(crypto::to_hex(crypto::sha256(std::as_bytes(std::span{code}))));
    }

    // ---------------------------------------------------------------------------------------------

    auto queueCall(const QUrl& url, SyncClient::Request request, SyncClient::Reply reply) -> void
    {
      REQUIRE(url == origin);
      calls.push_back({std::move(request), std::move(reply)});
    }

    // ---------------------------------------------------------------------------------------------

    auto transport() -> SyncClient::Transport
    {
      return [this](const QUrl& url, SyncClient::Request request, SyncClient::Reply reply) -> void
      { queueCall(url, std::move(request), std::move(reply)); };
    }

    // ---------------------------------------------------------------------------------------------

    auto next() -> Call
    {
      for (int i = 0; i < 12 && calls.empty(); ++i)
      {
        QCoreApplication::processEvents();
      }
      REQUIRE_FALSE(calls.empty());
      auto call = std::move(calls.front());
      calls.pop_front();
      return call;
    }

    // ---------------------------------------------------------------------------------------------

    auto nextUpload(quint64 base) -> Call
    {
      auto call = next();
      CHECK(call.request.method == "PUT");
      CHECK(call.request.path == "/v1/vault");
      const auto json = QJsonDocument::fromJson(call.request.body);
      const auto body = json.object();
      const auto revision = body.value(QStringLiteral("base"));
      CHECK(revision.toInteger() == base);
      return call;
    }

    // ---------------------------------------------------------------------------------------------

    auto checkNoRequest() -> void
    {
      QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
      QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
      CHECK(calls.empty());
    }

    // ---------------------------------------------------------------------------------------------

    auto respond(Call call) -> int
    {
      sync::HttpRequest request{call.request.method.toStdString(),
                                call.request.path.toStdString(),
                                {},
                                call.request.body.toStdString(),
                                now + skew};

      for (auto it = call.request.headers.cbegin(); it != call.request.headers.cend(); ++it)
      {
        const auto& key = it.key();
        const auto& value = it.value();
        request.headers.emplace(key.toStdString(), value.toStdString());
      }

      auto response = sync::handle(request, store);
      SyncClient::Response reply{response.status, {}, QByteArray::fromStdString(response.body)};
      for (const auto& [key, value] : response.headers)
      {
        reply.headers.insert(QByteArray::fromStdString(key), QByteArray::fromStdString(value));
      }
      call.reply(std::move(reply));
      return response.status;
    }

    // ---------------------------------------------------------------------------------------------

    auto drain() -> void
    {
      for (int i = 0; i < 60; ++i)
      {
        QCoreApplication::processEvents();
        if (!calls.empty())
        {
          respond(next());
        }
      }
      REQUIRE(calls.empty());
    }

    // ---------------------------------------------------------------------------------------------

    auto run(auto action) -> SyncClient::Result
    {
      std::optional<SyncClient::Result> result;
      action([&result](SyncClient::Result answer) -> void { result.emplace(std::move(answer)); });
      drain();
      REQUIRE(result.has_value());
      INFO(result->error.toStdString());
      return std::move(*result);
    }

    // ---------------------------------------------------------------------------------------------

    auto setup(Device& device) -> MfaSetup
    {
      REQUIRE(device.vault.create(password, password));
      REQUIRE(device.vault.saveEntry({}, QStringLiteral("Initial"), {}, {},
                                     QStringLiteral("secret"), {}));
      const auto created = run([&device](auto done) -> void
      { device.client.createAccount(invite, std::move(done)); });
      REQUIRE(created.status == 201);
      REQUIRE(created.error.isEmpty());
      REQUIRE(device.client.configured());

      const auto begun = run([&](auto done) -> void { device.client.beginMfa(std::move(done)); });
      REQUIRE(begun.status == 201);
      const auto secret = decodeSecret(begun.data[QStringLiteral("secret")]);
      const auto confirmed = run([&](auto done) -> void
      { device.client.confirmMfa(totp(secret), std::move(done)); });
      REQUIRE(confirmed.status == 200);
      const auto recovery = confirmed.data[QStringLiteral("recovery")].toString();

      REQUIRE_FALSE(recovery.isEmpty());
      REQUIRE(noError(device.client));
      now += 60;
      return {secret, recovery};
    }

    // ---------------------------------------------------------------------------------------------

    auto totp(const sync::TotpSecret& secret) const -> QString
    {
      const auto step = static_cast<std::uint64_t>(now / sync::totp_step_seconds);
      return QString::fromStdString(sync::totp_code(secret, step));
    }

    // ---------------------------------------------------------------------------------------------

    auto pair(Device& first, Device& second, SyncClient::Factor factor, const QString& code) -> void
    {
      const auto pairing = run([&first](auto done) -> void
      { first.client.pairingCode(std::move(done)); });
      REQUIRE(pairing.status == 201);
      const auto text = pairing.data[QStringLiteral("code")].toString();
      const auto joined = run([&](auto done) -> void
      { second.client.join(text, factor, code, std::move(done)); });

      REQUIRE(joined.status == 200);
      REQUIRE(joined.error.isEmpty());
      REQUIRE(second.client.joinReady());
      REQUIRE_FALSE(second.vault.vaultExists());
    }
  };

  // -----------------------------------------------------------------------------------------------

  auto read(const QString& path) -> QByteArray
  {
    QFile file{path};
    REQUIRE(file.open(QIODevice::ReadOnly));
    return file.readAll();
  }

  // -----------------------------------------------------------------------------------------------

  auto checkSecretsCleared(const SyncView& view) -> void
  {
    const auto secret = view.mfaSecret();
    const auto uri = view.otpauthUri();
    const auto qr = view.qrModules();
    const auto recovery = view.recoveryCode();
    const auto pairing = view.pairingCodeText();
    const auto devices = view.devices();

    CHECK(secret.isEmpty());
    CHECK(uri.isEmpty());
    CHECK(qr.isEmpty());
    CHECK(recovery.isEmpty());
    CHECK(pairing.isEmpty());
    CHECK(view.pairingExpires() == 0);
    CHECK(devices.isEmpty());
  }
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("live two-device sync", "[live-sync]")
{
  const auto url = qEnvironmentVariable("EPM_LIVE_SYNC_URL");
  const auto registrationInvite = qEnvironmentVariable("EPM_LIVE_SYNC_INVITE");
  const bool missingUrl = url.isEmpty();
  if (missingUrl || registrationInvite.isEmpty())
  {
    SKIP("Set EPM_LIVE_SYNC_URL and EPM_LIVE_SYNC_INVITE to run the live sync test.");
  }

  int argc = 1;
  char name[] = "test";
  char* argv[] = {name, nullptr};
  const QCoreApplication app{argc, argv};
  const QUrl originUrl{url, QUrl::StrictMode};
  LiveDevice first{originUrl};
  LiveDevice second{originUrl};

  joinLiveVault(first, second, registrationInvite);
  mergeLiveEdits(first, second);
  removeLiveDevice(first, second);
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("sync first device persists encrypted identity and resumes after unlock")
{
  Fixture f;
  const QString name = QStringLiteral("a");
  {
    Fixture::Device first{f, name};
    f.setup(first);
    const auto list = f.run([&](auto done) -> void { first.client.listDevices(std::move(done)); });
    REQUIRE(list.status == 200);
    const auto devices = list.data.toArray();
    REQUIRE(devices.size() == 1);

    const auto device = list.data[0][QStringLiteral("device")].toString();
    const auto id = device.toLatin1();

    const auto state = read(first.path + QStringLiteral(".sync"));
    CHECK_FALSE(state.contains(id));
    CHECK_FALSE(state.contains("EPS1"));
    CHECK_FALSE(state.contains("Initial"));

    first.client.syncNow();
    auto call = f.next();
    CHECK(call.request.path == "/v1/vault/since/1");
    const auto time = requestTime(call.request);
    CHECK(f.respond(std::move(call)) == 204);
    f.drain();

    Fixture::Device reopened{f, name};
    REQUIRE(reopened.vault.open(password));
    call = f.next();
    CHECK(call.request.path == "/v1/vault/since/1");
    CHECK(requestTime(call.request) == time + 1);
    CHECK(f.respond(std::move(call)) == 204);
    f.drain();

    REQUIRE(reopened.client.turnOff());
    CHECK_FALSE(reopened.client.configured());
    CHECK_FALSE(QFileInfo::exists(reopened.path + QStringLiteral(".sync")));
    CHECK(reopened.vault.vaultExists());
  }
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("sync pairing stays in memory until the master password opens the download")
{
  Fixture f;
  Fixture::Device first{f, QStringLiteral("a")};
  Fixture::Device second{f, QStringLiteral("b")};
  const auto [secret, recovery] = f.setup(first);
  f.pair(first, second, SyncClient::Factor::Recovery, recovery);

  CHECK_FALSE(second.client.unlockJoinedVault(QStringLiteral("wrong")));
  CHECK_FALSE(second.vault.unlocked());
  CHECK_FALSE(second.vault.vaultExists());
  CHECK_FALSE(QFileInfo::exists(second.path + QStringLiteral(".sync")));
  REQUIRE(second.client.unlockJoinedVault(password));
  REQUIRE(rowCount(second.vault) == 1);

  CHECK(entryTitle(second.vault, 0) == QStringLiteral("Initial"));
  CHECK(QFileInfo::exists(second.path + QStringLiteral(".sync")));
  f.drain();
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("sync can retry joining when saving the encrypted identity fails")
{
  Fixture f;
  Fixture::Device first{f, QStringLiteral("a")};
  Fixture::Device second{f, QStringLiteral("b")};
  const auto [secret, recovery] = f.setup(first);
  f.pair(first, second, SyncClient::Factor::Totp, f.totp(secret));
  const auto syncPath = second.path + QStringLiteral(".sync");
  REQUIRE(QDir{}.mkdir(syncPath));

  CHECK_FALSE(second.client.unlockJoinedVault(password));
  CHECK_FALSE(noError(second.client));
  CHECK_FALSE(second.vault.unlocked());
  CHECK_FALSE(second.vault.vaultExists());
  CHECK(second.client.pendingJoin());
  CHECK(second.client.joinReady());

  REQUIRE(QDir{}.rmdir(syncPath));
  REQUIRE(second.client.unlockJoinedVault(password));
  CHECK(second.vault.unlocked());
  CHECK(QFileInfo{syncPath}.isFile());
  CHECK_FALSE(second.client.pendingJoin());
  CHECK_FALSE(second.client.joinReady());
  f.drain();
  CHECK(noError(second.client));
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("sync merges the server vault after restoring a local backup at the same revision")
{
  Fixture f;
  Fixture::Device first{f, QStringLiteral("a")};
  Fixture::Device second{f, QStringLiteral("b")};
  const auto [secret, recovery] = f.setup(first);
  const auto title = QStringLiteral("Added after backup");
  REQUIRE(first.vault.saveEntry({}, title, {}, {}, {}, {}));
  f.drain();

  REQUIRE(noError(first.client));
  REQUIRE(first.vault.backupExists());
  REQUIRE(first.vault.restoreBackup(password));
  REQUIRE(first.vault.unlocked());
  REQUIRE(rowCount(first.vault) == 1);

  auto since = f.next();
  CHECK(since.request.path == "/v1/vault/since/2");
  REQUIRE(f.respond(std::move(since)) == 204);
  auto full = f.next();
  CHECK(full.request.method == "GET");
  CHECK(full.request.path == "/v1/vault");
  REQUIRE(f.respond(std::move(full)) == 200);

  auto put = f.next();
  CHECK(put.request.method == "PUT");
  REQUIRE(f.respond(std::move(put)) == 200);
  f.drain();
  REQUIRE(noError(first.client));
  REQUIRE(rowCount(first.vault) == 2);
  CHECK(entryTitle(first.vault, 1) == title);

  f.pair(first, second, SyncClient::Factor::Totp, f.totp(secret));
  REQUIRE(second.client.unlockJoinedVault(password));
  REQUIRE(rowCount(second.vault) == 2);
  CHECK(entryTitle(second.vault, 1) == title);
  f.drain();
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("sync on activation waits five minutes unless a local edit still needs uploading")
{
  Fixture f;
  Fixture::Device first{f, QStringLiteral("a")};
  f.setup(first);
  f.now += 239;
  first.client.applicationActivated();
  QCoreApplication::processEvents();
  CHECK(f.calls.empty());
  CHECK_FALSE(first.client.busy());

  ++f.now;
  first.client.applicationActivated();
  auto clean = f.next();
  CHECK(clean.request.path == "/v1/vault/since/1");
  REQUIRE(f.respond(std::move(clean)) == 204);
  f.drain();

  REQUIRE(first.vault.saveEntry({}, QStringLiteral("Pending edit"), {}, {}, {}, {}));
  auto failedPut = f.nextUpload(1);
  failedPut.reply({});
  f.drain();
  CHECK_FALSE(noError(first.client));

  first.client.applicationActivated();
  REQUIRE(f.respond(f.nextUpload(1)) == 200);
  f.drain();
  REQUIRE(noError(first.client));

  first.client.applicationActivated();
  QCoreApplication::processEvents();
  CHECK(f.calls.empty());
  CHECK_FALSE(first.client.busy());
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("sync fetches the full vault after a conflict merge fails to upload")
{
  Fixture f;
  Fixture::Device first{f, QStringLiteral("a")};
  Fixture::Device second{f, QStringLiteral("b")};
  const auto [secret, recovery] = f.setup(first);
  f.pair(first, second, SyncClient::Factor::Totp, f.totp(secret));
  REQUIRE(second.client.unlockJoinedVault(password));
  f.drain();

  REQUIRE(second.vault.saveEntry({}, QStringLiteral("Remote edit"), {}, {}, {}, {}));
  REQUIRE(f.respond(f.nextUpload(1)) == 200);
  f.drain();
  REQUIRE(first.vault.saveEntry({}, QStringLiteral("Local edit"), {}, {}, {}, {}));
  REQUIRE(f.respond(f.nextUpload(1)) == 409);
  auto since = f.next();
  CHECK(since.request.path == "/v1/vault/since/1");
  REQUIRE(f.respond(std::move(since)) == 200);

  auto merged = f.nextUpload(2);
  merged.reply({503, {{"x-epm-server-time", QByteArray::number(f.now)}}, R"({"error":"busy"})"});
  f.drain();
  CHECK_FALSE(first.client.synced());
  CHECK(rowCount(first.vault) == 3);
  CHECK(first.client.error() == QStringLiteral("The sync server is busy. Your change is saved on "
                                               "this device and will sync later."));

  first.client.applicationActivated();
  since = f.next();
  CHECK(since.request.path == "/v1/vault/since/2");
  REQUIRE(f.respond(std::move(since)) == 204);

  auto full = f.next();
  CHECK(full.request.method == "GET");
  CHECK(full.request.path == "/v1/vault");
  REQUIRE(f.respond(std::move(full)) == 200);
  REQUIRE(f.respond(f.nextUpload(2)) == 200);
  f.drain();
  CHECK(first.client.synced());

  second.client.syncNow();
  f.drain();
  CHECK(rowCount(second.vault) == 3);
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("safe saves upload once without downloading")
{
  const auto edits = GENERATE(1, 3);
  Fixture f;
  Fixture::Device first{f, QStringLiteral("a")};
  Fixture::Device second{f, QStringLiteral("b")};
  const auto [secret, recovery] = f.setup(first);

  first.vault.lock();
  REQUIRE(first.vault.open(password));
  REQUIRE(f.respond(f.next()) == 204);
  f.drain();

  for (int i = 0; i < edits; ++i)
  {
    const auto title = QStringLiteral("Saved entry %1").arg(i);
    REQUIRE(first.vault.saveEntry({}, title, {}, {}, {}, {}));
  }

  CHECK_FALSE(first.client.synced());
  first.client.applicationActivated();
  f.checkNoRequest();
  REQUIRE(f.respond(f.nextUpload(1)) == 200);
  f.checkNoRequest();
  CHECK(first.client.synced());

  f.pair(first, second, SyncClient::Factor::Totp, f.totp(secret));
  REQUIRE(second.client.unlockJoinedVault(password));
  REQUIRE(rowCount(second.vault) == 1 + edits);
  for (int i = 0; i < edits; ++i)
  {
    const auto title = QStringLiteral("Saved entry %1").arg(i);
    CHECK(entryTitle(second.vault, 1 + i) == title);
  }
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("unlock uploads a save that was waiting when the vault locked")
{
  Fixture f;
  Fixture::Device first{f, QStringLiteral("a"), 30'000};
  f.setup(first);
  REQUIRE(first.vault.saveEntry({}, QStringLiteral("Unsent edit"), {}, {}, {}, {}));
  first.vault.lock();
  f.checkNoRequest();
  REQUIRE(first.vault.open(password));

  CHECK_FALSE(first.client.synced());

  auto since = f.next();
  CHECK(since.request.path == "/v1/vault/since/1");
  REQUIRE(f.respond(std::move(since)) == 204);

  auto full = f.next();
  CHECK(full.request.path == "/v1/vault");
  REQUIRE(f.respond(std::move(full)) == 200);
  REQUIRE(f.respond(f.nextUpload(1)) == 200);
  f.drain();
  CHECK(first.client.synced());
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("a save during an upload waits for its own timer")
{
  Fixture f;
  Fixture::Device first{f, QStringLiteral("a")};
  f.setup(first);
  REQUIRE(first.vault.saveEntry({}, QStringLiteral("First edit"), {}, {}, {}, {}));
  auto firstPut = f.nextUpload(1);
  REQUIRE(first.vault.saveEntry({}, QStringLiteral("During upload"), {}, {}, {}, {}));

  REQUIRE(f.respond(std::move(firstPut)) == 200);
  f.checkNoRequest();
  CHECK_FALSE(first.client.busy());
  CHECK_FALSE(first.client.synced());

  REQUIRE(f.respond(f.nextUpload(2)) == 200);
  f.drain();
  CHECK(first.client.synced());
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("a save during an unchanged download is not sent until its timer expires")
{
  Fixture f;
  Fixture::Device first{f, QStringLiteral("a")};
  f.setup(first);
  first.client.syncNow();
  auto since = f.next();
  CHECK(since.request.path == "/v1/vault/since/1");
  REQUIRE(first.vault.saveEntry({}, QStringLiteral("During download"), {}, {}, {}, {}));

  REQUIRE(f.respond(std::move(since)) == 204);
  f.checkNoRequest();
  CHECK_FALSE(first.client.busy());
  CHECK_FALSE(first.client.synced());

  REQUIRE(f.respond(f.nextUpload(1)) == 200);
  f.drain();
  CHECK(first.client.synced());
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("deactivation dispatches a pending upload before the vault locks")
{
  Fixture f;
  Fixture::Device first{f, QStringLiteral("a"), 30'000};
  f.setup(first);
  REQUIRE(first.vault.saveEntry({}, QStringLiteral("Before suspend"), {}, {}, {}, {}));
  f.checkNoRequest();
  first.client.applicationDeactivated();
  REQUIRE(f.calls.size() == 1);
  first.vault.lock();

  REQUIRE(f.respond(f.nextUpload(1)) == 200);
  f.drain();
  CHECK_FALSE(first.client.busy());
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("manual sync and pairing flush waiting saves immediately")
{
  Fixture f;
  Fixture::Device first{f, QStringLiteral("a"), 30'000};
  f.setup(first);
  REQUIRE(first.vault.saveEntry({}, QStringLiteral("Manual edit"), {}, {}, {}, {}));
  first.client.syncNow();
  REQUIRE(f.respond(f.nextUpload(1)) == 200);
  f.drain();
  CHECK(first.client.synced());

  REQUIRE(first.vault.saveEntry({}, QStringLiteral("Before pairing"), {}, {}, {}, {}));
  first.client.pairingCode();
  REQUIRE(f.respond(f.nextUpload(2)) == 200);
  auto pair = f.next();
  CHECK(pair.request.method == "POST");
  CHECK(pair.request.path == "/v1/pairing");
  REQUIRE(f.respond(std::move(pair)) == 201);

  f.drain();
  CHECK(first.client.synced());
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("sync rejects a bad remote vault, clock skew, and replies after lock")
{
  Fixture f;
  Fixture::Device first{f, QStringLiteral("a")};
  Fixture::Device second{f, QStringLiteral("b")};
  const auto [secret, recovery] = f.setup(first);
  f.pair(first, second, SyncClient::Factor::Totp, f.totp(secret));
  REQUIRE(second.client.unlockJoinedVault(password));
  f.drain();

  const auto before = read(first.path);
  const auto backup = QFileInfo::exists(first.path + QStringLiteral(".bak"));

  first.client.syncNow();
  auto call = f.next();
  call.reply({200, {{"x-epm-server-time", QByteArray::number(f.now)}},
              R"({"revision":2,"blob":"YmFk"})"});
  f.drain();
  CHECK_FALSE(noError(first.client));
  CHECK(read(first.path) == before);

  f.skew = 301;
  const auto skewed = f.run([&](auto done) -> void { first.client.syncNow(std::move(done)); });
  CHECK(skewed.error.contains(QStringLiteral("clock")));
  CHECK(read(first.path) == before);
  f.skew = 0;

  REQUIRE(second.vault.saveEntry({}, QStringLiteral("Remote edit"), {}, {}, {}, {}));
  f.drain();
  first.client.syncNow();
  call = f.next();
  first.vault.lock();
  const auto state = read(first.path + QStringLiteral(".sync"));
  CHECK(f.respond(std::move(call)) == 200);
  f.drain();

  CHECK_FALSE(first.client.busy());
  CHECK(read(first.path) == before);
  CHECK(read(first.path + QStringLiteral(".sync")) == state);
  CHECK(QFileInfo::exists(first.path + QStringLiteral(".bak")) == backup);
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("sync removed devices and deleted accounts cannot change a local vault")
{
  Fixture f;
  Fixture::Device first{f, QStringLiteral("a")};
  Fixture::Device second{f, QStringLiteral("b")};
  const auto [secret, recovery] = f.setup(first);
  f.pair(first, second, SyncClient::Factor::Totp, f.totp(secret));
  REQUIRE(second.client.unlockJoinedVault(password));
  f.drain();

  const auto secondList = f.run([&second](auto done) -> void
  { second.client.listDevices(std::move(done)); });
  const auto devices = secondList.data.toArray();
  REQUIRE(devices.size() == 2);

  second.client.syncNow();
  auto call = f.next();
  const auto id = QString::fromLatin1(call.request.headers.value("x-epm-device"));
  CHECK(f.respond(std::move(call)) == 204);
  f.drain();
  const auto removed = f.run([&](auto done) -> void
  { first.client.removeDevice(id, std::move(done)); });
  REQUIRE(removed.status == 204);

  const auto secondBefore = read(second.path);
  const auto revoked = f.run([&](auto done) -> void { second.client.syncNow(std::move(done)); });
  CHECK(revoked.status == 401);
  CHECK_FALSE(revoked.error.isEmpty());
  CHECK(read(second.path) == secondBefore);

  const auto firstBefore = read(first.path);
  const auto deleted = f.run([&first](auto done) -> void
  { first.client.deleteAccount(std::move(done)); });
  CHECK(deleted.status == 204);
  CHECK_FALSE(first.client.configured());
  CHECK(read(first.path) == firstBefore);
  CHECK_FALSE(QFileInfo::exists(first.path + QStringLiteral(".sync")));
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("editing follows the opened entry after a remote deletion shifts the rows")
{
  Fixture f;
  Fixture::Device first{f, QStringLiteral("a")};
  Fixture::Device second{f, QStringLiteral("b")};
  const auto [secret, recovery] = f.setup(first);
  REQUIRE(first.vault.saveEntry({}, QStringLiteral("Opened"), {}, {}, {}, {}));
  REQUIRE(first.vault.saveEntry({}, QStringLiteral("Another entry"), {}, {}, {}, {}));
  f.drain();

  f.pair(first, second, SyncClient::Factor::Totp, f.totp(secret));
  REQUIRE(second.client.unlockJoinedVault(password));
  f.drain();
  const auto opened = first.vault.entry(entryId(first.vault, 1));
  const auto openedId = opened.value(QStringLiteral("id"));
  const auto id = openedId.toString();
  REQUIRE_FALSE(id.isEmpty());

  REQUIRE(second.vault.removeEntry(entryId(second.vault, 0)));
  f.drain();
  first.client.syncNow();
  f.drain();
  REQUIRE(rowCount(first.vault) == 2);
  CHECK(entryId(first.vault, 0) == id);
  const auto otherId = entryId(first.vault, 1);

  const auto unchanged = first.vault.entry(otherId);
  REQUIRE(first.vault.saveEntry(id, QStringLiteral("Edited"), {}, {}, {}, {}));
  CHECK(first.vault.entry(otherId) == unchanged);
  CHECK(entryTitle(first.vault, 0) == QStringLiteral("Edited"));
  f.drain();
  second.client.syncNow();
  f.drain();

  REQUIRE(second.vault.removeEntry(id));
  f.drain();
  first.client.syncNow();
  f.drain();
  CHECK_FALSE(first.vault.saveEntry(id, QStringLiteral("Unsaved"), {}, {}, {}, {}));
  CHECK(first.vault.error() ==
        QStringLiteral("This entry no longer exists. Your changes were not saved."));

  CHECK(rowCount(first.vault) == 1);
  CHECK(first.vault.entry(otherId) == unchanged);
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("sync view exposes setup, upload and device state and clears it on lock")
{
  Fixture f;
  Fixture::Device first{f, QStringLiteral("a")};
  SyncView view{first.client, first.vault};
  REQUIRE(first.vault.create(password, password));
  CHECK(view.available());
  view.createAccount(invite);
  CHECK(view.busy());
  f.drain();

  REQUIRE(view.configured());
  CHECK_FALSE(view.synced());
  view.pairingCode();
  f.drain();
  CHECK(view.mfaRequired());
  CHECK(view.error() ==
        QStringLiteral("Set up an authenticator before requesting a pairing code."));

  view.beginMfa();
  f.drain();

  CHECK(view.mfaPending());
  CHECK_FALSE(view.mfaReplacing());
  const auto text = view.mfaSecret();
  const auto secret = decodeSecret(QJsonValue{text});
  const auto uri =
      QStringLiteral("otpauth://totp/EPasswordManager?secret=%1&issuer=EPasswordManager");
  const auto expected = uri.arg(text);
  CHECK(view.otpauthUri() == expected);

  const auto qr = view.qrModules();
  REQUIRE(qr.size() >= 21);
  const auto top = qr.first();
  CHECK(top.startsWith(QStringLiteral("1111111")));
  for (const auto& row : qr)
  {
    const auto width = qr.size();
    CHECK(row.size() == width);
    CHECK(std::ranges::all_of(row, [](QChar ch) -> bool { return ch == '0' || ch == '1'; }));
  }

  view.confirmMfa(QStringLiteral("wrong"));
  f.drain();
  CHECK(view.error() ==
        QStringLiteral("The authenticator code was rejected or setup is no longer pending."));
  CHECK(view.mfaSecret() == text);

  view.confirmMfa(f.totp(secret));
  f.drain();
  CHECK_FALSE(view.mfaRequired());
  CHECK_FALSE(view.mfaPending());
  CHECK(view.synced());

  const auto recovery = view.recoveryCode();
  REQUIRE_FALSE(recovery.isEmpty());
  view.pairingCode();
  f.drain();
  const auto pairing = view.pairingCodeText();
  REQUIRE_FALSE(pairing.isEmpty());
  CHECK(view.pairingExpires() == f.now + sync::pairing_ttl_seconds);
  view.refreshDevices();

  f.drain();
  const auto devices = view.devices();
  REQUIRE(devices.size() == 1);
  const auto row = devices.first();
  const auto device = row.toMap();
  const auto id = first.client.deviceId();
  const auto added = device.value(QStringLiteral("added"));

  CHECK(device.value(QStringLiteral("id")) == id);
  CHECK(added.toLongLong() == f.now);
  const auto thisDevice = device.value(QStringLiteral("thisDevice"));
  CHECK(thisDevice.toBool());

  f.now += 60;
  view.replaceMfa(f.totp(secret), false);
  f.drain();
  const auto rotated = decodeSecret(QJsonValue{view.mfaSecret()});
  first.vault.lock();
  checkSecretsCleared(view);
  REQUIRE(first.vault.open(password));
  f.drain();

  checkSecretsCleared(view);
  CHECK(view.synced());
  CHECK(view.mfaPending());
  CHECK(view.mfaReplacing());
  f.now += 60;
  view.confirmMfa(f.totp(rotated));
  f.drain();

  const auto newRecovery = view.recoveryCode();
  CHECK_FALSE(newRecovery.isEmpty());
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("sync view distinguishes pairing, recovery and network failures and retries download")
{
  Fixture f;
  Fixture::Device first{f, QStringLiteral("a")};
  Fixture::Device second{f, QStringLiteral("b")};
  SyncView source{first.client, first.vault};
  SyncView target{second.client, second.vault};
  const auto [secret, recovery] = f.setup(first);
  source.pairingCode();
  f.drain();

  const auto pairing = source.pairingCodeText();
  const auto wrong = QStringLiteral("wrong");
  target.join(wrong, f.totp(secret), false);
  f.drain();
  CHECK(target.error() == QStringLiteral("The pairing code is invalid or has expired."));
  target.join(pairing, wrong, true);
  f.drain();
  CHECK(target.error() == QStringLiteral("The recovery code was rejected."));

  target.join(pairing, recovery, true);
  REQUIRE(f.respond(f.next()) == 201);
  auto download = f.next();
  CHECK(download.request.method == "GET");
  second.vault.lock();
  REQUIRE(target.pendingJoin());
  download.reply({});
  f.drain();

  CHECK(target.pendingJoin());
  CHECK_FALSE(target.joinReady());
  CHECK(target.error() ==
        QStringLiteral("Could not reach the sync server. Check your network connection."));
  target.retryDownload();
  f.drain();
  REQUIRE(target.joinReady());

  CHECK_FALSE(target.unlockJoined(wrong));
  REQUIRE(target.unlockJoined(password));
  CHECK(target.synced());
  CHECK(target.mfaRequired());

  target.beginMfa();
  f.drain();
  const auto newSecret = decodeSecret(QJsonValue{target.mfaSecret()});
  f.now += 60;
  target.confirmMfa(f.totp(newSecret));
  f.drain();
  CHECK_FALSE(target.mfaRequired());
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("sync view clears in-flight secrets and tolerates destruction before callbacks")
{
  Fixture f;
  Fixture::Device first{f, QStringLiteral("a")};
  auto view = std::make_unique<SyncView>(first.client, first.vault);
  REQUIRE(first.vault.create(password, password));
  view->createAccount(invite);
  f.drain();
  view->syncNow();
  f.drain();

  CHECK(view->mfaRequired());
  CHECK(view->error() == QStringLiteral("Set up an authenticator before uploading the vault."));
  view->beginMfa();
  auto setup = f.next();
  view->clearSecrets();
  REQUIRE(f.respond(std::move(setup)) == 201);
  f.drain();

  checkSecretsCleared(*view);
  CHECK(view->mfaPending());

  view->beginMfa();
  setup = f.next();
  view.reset();
  REQUIRE(f.respond(std::move(setup)) == 201);
  f.drain();
  CHECK_FALSE(first.client.busy());
}

// -------------------------------------------------------------------------------------------------
