#include <epm/app/session.hpp>
#include <epm/app/sync_client.hpp>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <cstddef>
#include <deque>
#include <optional>
#include <span>
#include <string_view>
#include <utility>

#include <catch2/catch_test_macros.hpp>

import epm.crypto;
import epm.sync;

using epm::app::Session;
using epm::app::SyncClient;

// ---------------------------------------------------------------------------------------------------------------------

namespace
{
  namespace sync = epm::sync;
  namespace crypto = epm::crypto;
  const QString password = QStringLiteral("correct-horse-staple-7");
  const QString invite = QStringLiteral("AAAA-AAAA-AAAA-AAAA-AAAA-AAAA-AA");
  const QUrl origin{QStringLiteral("https://sync.invalid")};

  struct Fixture
  {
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

      Device(Fixture& fixture, const QString& name)
          : path{fixture.folder.filePath(name)}, vault{path, 1, 8},
            client{vault, fixture.transport(), origin, [&fixture]() -> qint64
                   {
                     return fixture.now;
                   }}
      {
      }
    };

    Fixture()
    {
      REQUIRE(folder.isValid());
      constexpr std::string_view code = "AAAAAAAAAAAAAAAAAAAAAAAAAA";
      store.add_invite(crypto::to_hex(crypto::sha256(std::as_bytes(std::span{code}))));
    }

    auto transport() -> SyncClient::Transport
    {
      return [this](const QUrl& url, SyncClient::Request request, SyncClient::Reply reply) -> void
      {
        REQUIRE(url == origin);
        calls.push_back({std::move(request), std::move(reply)});
      };
    }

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

    auto respond(Call call) -> int
    {
      sync::HttpRequest request{call.request.method.toStdString(),
                                call.request.path.toStdString(),
                                {},
                                call.request.body.toStdString(),
                                now + skew};
      for (auto it = call.request.headers.cbegin(); it != call.request.headers.cend(); ++it)
      {
        request.headers.emplace(it.key().toStdString(), it.value().toStdString());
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

    auto run(auto action) -> SyncClient::Result
    {
      std::optional<SyncClient::Result> result;
      action([&result](SyncClient::Result answer) -> void { result.emplace(std::move(answer)); });
      drain();
      REQUIRE(result.has_value());
      INFO(result->error.toStdString());
      return std::move(*result);
    }

    auto setup(Device& device) -> std::pair<sync::TotpSecret, QString>
    {
      REQUIRE(device.vault.create(password, password));
      REQUIRE(device.vault.saveEntry(-1, QStringLiteral("Initial"), {}, {}, QStringLiteral("secret"), {}));
      const auto created = run([&](auto done) -> void { device.client.createAccount(invite, std::move(done)); });
      REQUIRE(created.status == 201);
      REQUIRE(created.error.isEmpty());
      REQUIRE(device.client.configured());
      const auto begun = run([&](auto done) -> void { device.client.beginMfa(std::move(done)); });
      REQUIRE(begun.status == 201);
      const auto encoded = begun.data[QStringLiteral("secret")].toString().toLatin1();
      REQUIRE(encoded.size() == 32);
      const QByteArray alphabet{"ABCDEFGHIJKLMNOPQRSTUVWXYZ234567"};
      sync::TotpSecret secret{};
      unsigned int buffer = 0;
      qsizetype index = 0;
      int bits = 0;
      for (const auto ch : encoded)
      {
        const auto digit = alphabet.indexOf(ch);
        REQUIRE(digit >= 0);
        buffer = (buffer << 5) | static_cast<unsigned int>(digit);
        bits += 5;
        if (bits >= 8)
        {
          bits -= 8;
          secret.at(static_cast<std::size_t>(index++)) = static_cast<std::byte>((buffer >> bits) & 255u);
        }
      }
      const auto confirmed = run([&](auto done) -> void { device.client.confirmMfa(totp(secret), std::move(done)); });
      REQUIRE(confirmed.status == 200);
      const auto recovery = confirmed.data[QStringLiteral("recovery")].toString();
      REQUIRE_FALSE(recovery.isEmpty());
      REQUIRE(device.client.error().isEmpty());
      now += 60;
      return {secret, recovery};
    }

    auto totp(const sync::TotpSecret& secret) const -> QString
    {
      return QString::fromStdString(sync::totp_code(secret, static_cast<std::uint64_t>(now / sync::totp_step_seconds)));
    }

    auto pair(Device& first, Device& second, SyncClient::Factor factor, const QString& code) -> void
    {
      const auto pairing = run([&](auto done) -> void { first.client.pairingCode(std::move(done)); });
      REQUIRE(pairing.status == 201);
      const auto text = pairing.data[QStringLiteral("code")].toString();
      const auto joined = run([&](auto done) -> void { second.client.join(text, factor, code, std::move(done)); });
      REQUIRE(joined.status == 200);
      REQUIRE(joined.error.isEmpty());
      REQUIRE(second.client.joinReady());
      REQUIRE_FALSE(second.vault.vaultExists());
    }
  };

  // -------------------------------------------------------------------------------------------------------------------

  auto read(const QString& path) -> QByteArray
  {
    QFile file{path};
    REQUIRE(file.open(QIODevice::ReadOnly));
    return file.readAll();
  }
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("sync first device persists encrypted identity and resumes after unlock")
{
  Fixture f;
  const QString name = QStringLiteral("a");
  {
    Fixture::Device first{f, name};
    f.setup(first);
    const auto list = f.run([&](auto done) -> void { first.client.listDevices(std::move(done)); });
    REQUIRE(list.status == 200);
    REQUIRE(list.data.toArray().size() == 1);
    const auto id = list.data[0][QStringLiteral("device")].toString().toLatin1();
    const auto state = read(first.path + QStringLiteral(".sync"));
    CHECK_FALSE(state.contains(id));
    CHECK_FALSE(state.contains("EPS1"));
    CHECK_FALSE(state.contains("Initial"));
    first.client.syncNow();
    auto call = f.next();
    CHECK(call.request.path == "/v1/vault/since/1");
    const auto requestTime = call.request.headers.value("x-epm-time").toLongLong();
    CHECK(f.respond(std::move(call)) == 204);
    f.drain();

    Fixture::Device reopened{f, name};
    REQUIRE(reopened.vault.open(password));
    call = f.next();
    CHECK(call.request.path == "/v1/vault/since/1");
    CHECK(call.request.headers.value("x-epm-time").toLongLong() == requestTime + 1);
    CHECK(f.respond(std::move(call)) == 204);
    f.drain();
    REQUIRE(reopened.client.turnOff());
    CHECK_FALSE(reopened.client.configured());
    CHECK_FALSE(QFileInfo::exists(reopened.path + QStringLiteral(".sync")));
    CHECK(reopened.vault.vaultExists());
  }
}

// ---------------------------------------------------------------------------------------------------------------------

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
  REQUIRE(second.vault.entries()->rowCount() == 1);
  CHECK(second.vault.entry(0).value(QStringLiteral("title")) == QStringLiteral("Initial"));
  CHECK(QFileInfo::exists(second.path + QStringLiteral(".sync")));
  f.drain();
}

// ---------------------------------------------------------------------------------------------------------------------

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
  CHECK_FALSE(second.client.error().isEmpty());
  CHECK_FALSE(second.vault.unlocked());
  CHECK_FALSE(second.vault.vaultExists());
  CHECK(second.client.pendingJoin());
  CHECK(second.client.joinReady());

  REQUIRE(QDir{}.rmdir(syncPath));
  REQUIRE(second.client.unlockJoinedVault(password));
  CHECK(second.vault.unlocked());
  CHECK(QFileInfo(syncPath).isFile());
  CHECK_FALSE(second.client.pendingJoin());
  CHECK_FALSE(second.client.joinReady());
  f.drain();
  CHECK(second.client.error().isEmpty());
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("sync merges the server vault after restoring a local backup at the same revision")
{
  Fixture f;
  Fixture::Device first{f, QStringLiteral("a")};
  Fixture::Device second{f, QStringLiteral("b")};
  const auto [secret, recovery] = f.setup(first);
  const auto title = QStringLiteral("Added after backup");
  REQUIRE(first.vault.saveEntry(-1, title, {}, {}, {}, {}));
  f.drain();
  REQUIRE(first.client.error().isEmpty());
  REQUIRE(first.vault.backupExists());
  first.vault.lock();
  REQUIRE(first.vault.restoreBackup(password));
  REQUIRE(first.vault.unlocked());
  REQUIRE(first.vault.entries()->rowCount() == 1);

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
  REQUIRE(first.client.error().isEmpty());
  REQUIRE(first.vault.entries()->rowCount() == 2);
  CHECK(first.vault.entry(1).value(QStringLiteral("title")) == title);

  f.pair(first, second, SyncClient::Factor::Totp, f.totp(secret));
  REQUIRE(second.client.unlockJoinedVault(password));
  REQUIRE(second.vault.entries()->rowCount() == 2);
  CHECK(second.vault.entry(1).value(QStringLiteral("title")) == title);
  f.drain();
}

// ---------------------------------------------------------------------------------------------------------------------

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

  REQUIRE(first.vault.saveEntry(-1, QStringLiteral("Pending edit"), {}, {}, {}, {}));
  REQUIRE(f.respond(f.next()) == 204);
  REQUIRE(f.respond(f.next()) == 200);
  auto failedPut = f.next();
  REQUIRE(failedPut.request.method == "PUT");
  failedPut.reply({});
  f.drain();
  CHECK_FALSE(first.client.error().isEmpty());

  first.client.applicationActivated();
  auto retry = f.next();
  CHECK(retry.request.path == "/v1/vault/since/1");
  REQUIRE(f.respond(std::move(retry)) == 204);
  f.drain();
  REQUIRE(first.client.error().isEmpty());
  first.client.applicationActivated();
  QCoreApplication::processEvents();
  CHECK(f.calls.empty());
  CHECK_FALSE(first.client.busy());
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("sync retries conflicts and preserves edits made during a download and upload")
{
  Fixture f;
  Fixture::Device first{f, QStringLiteral("a")};
  Fixture::Device second{f, QStringLiteral("b")};
  const auto [secret, recovery] = f.setup(first);
  f.pair(first, second, SyncClient::Factor::Totp, f.totp(secret));
  REQUIRE(second.client.unlockJoinedVault(password));
  f.drain();
  REQUIRE(first.vault.saveEntry(-1, QStringLiteral("First edit"), {}, {}, {}, {}));
  auto get = f.next();
  CHECK(f.respond(std::move(get)) == 204);
  auto full = f.next();
  REQUIRE(full.request.path == "/v1/vault");
  CHECK(f.respond(std::move(full)) == 200);
  auto firstPut = f.next();
  REQUIRE(firstPut.request.method == "PUT");

  REQUIRE(second.vault.saveEntry(-1, QStringLiteral("Second edit"), {}, {}, {}, {}));
  auto secondGet = f.next();
  const auto secondId = secondGet.request.headers.value("x-epm-device");
  REQUIRE(second.vault.saveEntry(-1, QStringLiteral("Second while downloading"), {}, {}, {}, {}));
  CHECK(f.respond(std::move(secondGet)) == 204);
  full = f.next();
  REQUIRE(full.request.path == "/v1/vault");
  CHECK(f.respond(std::move(full)) == 200);
  auto secondPut = f.next();
  REQUIRE(secondPut.request.method == "PUT");
  CHECK(f.respond(std::move(secondPut)) == 200);
  CHECK(f.respond(std::move(firstPut)) == 409);
  auto retry = f.next();
  if (retry.request.headers.value("x-epm-device") == secondId)
  {
    CHECK(f.respond(std::move(retry)) == 204);
    retry = f.next();
  }
  CHECK(retry.request.path == "/v1/vault/since/1");
  CHECK(f.respond(std::move(retry)) == 200);
  auto mergedPut = f.next();
  if (mergedPut.request.headers.value("x-epm-device") == secondId)
  {
    CHECK(mergedPut.request.path == "/v1/vault/since/2");
    CHECK(f.respond(std::move(mergedPut)) == 204);
    mergedPut = f.next();
  }
  REQUIRE(mergedPut.request.method == "PUT");
  REQUIRE(first.vault.saveEntry(-1, QStringLiteral("First while uploading"), {}, {}, {}, {}));
  CHECK(f.respond(std::move(mergedPut)) == 200);
  f.drain();
  CHECK(first.client.error().isEmpty());
  const auto synced = f.run([&](auto done) -> void { second.client.syncNow(std::move(done)); });
  REQUIRE(synced.error.isEmpty());
  CHECK(first.vault.entries()->rowCount() == 5);
  CHECK(second.vault.entries()->rowCount() == 5);
  CHECK(second.vault.backupExists());
}

// ---------------------------------------------------------------------------------------------------------------------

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
  call.reply({200, {{"x-epm-server-time", QByteArray::number(f.now)}}, R"({"revision":2,"blob":"YmFk"})"});
  f.drain();
  CHECK_FALSE(first.client.error().isEmpty());
  CHECK(read(first.path) == before);

  f.skew = 301;
  const auto skewed = f.run([&](auto done) -> void { first.client.syncNow(std::move(done)); });
  CHECK(skewed.error.contains(QStringLiteral("clock")));
  CHECK(read(first.path) == before);
  f.skew = 0;

  REQUIRE(second.vault.saveEntry(-1, QStringLiteral("Remote edit"), {}, {}, {}, {}));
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

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("sync removed devices and deleted accounts cannot change a local vault")
{
  Fixture f;
  Fixture::Device first{f, QStringLiteral("a")};
  Fixture::Device second{f, QStringLiteral("b")};
  const auto [secret, recovery] = f.setup(first);
  f.pair(first, second, SyncClient::Factor::Totp, f.totp(secret));
  REQUIRE(second.client.unlockJoinedVault(password));
  f.drain();

  const auto secondList = f.run([&](auto done) -> void { second.client.listDevices(std::move(done)); });
  REQUIRE(secondList.data.toArray().size() == 2);
  second.client.syncNow();
  auto call = f.next();
  const auto id = QString::fromLatin1(call.request.headers.value("x-epm-device"));
  CHECK(f.respond(std::move(call)) == 204);
  f.drain();
  const auto removed = f.run([&](auto done) -> void { first.client.removeDevice(id, std::move(done)); });
  REQUIRE(removed.status == 204);
  const auto secondBefore = read(second.path);
  const auto revoked = f.run([&](auto done) -> void { second.client.syncNow(std::move(done)); });
  CHECK(revoked.status == 401);
  CHECK_FALSE(revoked.error.isEmpty());
  CHECK(read(second.path) == secondBefore);

  const auto firstBefore = read(first.path);
  const auto deleted = f.run([&](auto done) -> void { first.client.deleteAccount(std::move(done)); });
  CHECK(deleted.status == 204);
  CHECK_FALSE(first.client.configured());
  CHECK(read(first.path) == firstBefore);
  CHECK_FALSE(QFileInfo::exists(first.path + QStringLiteral(".sync")));
}

// ---------------------------------------------------------------------------------------------------------------------
