#include <epm/app/update_checker.hpp>

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QList>
#include <QSettings>
#include <QTemporaryDir>
#include <QVariant>
#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <utility>

#include <catch2/catch_test_macros.hpp>

import epm.crypto;

using epm::app::UpdateChecker;

// ---------------------------------------------------------------------------------------------------------------------

namespace
{
  struct FakeFetch
  {
    QHash<QString, std::optional<QByteArray>> replies;
    QList<QUrl> urls;
    QList<qint64> limits;

    auto fetch() -> UpdateChecker::Fetch
    {
      return [this](const QUrl& url, qint64 maxBytes, UpdateChecker::Reply reply) -> void
      {
        urls.append(url);
        limits.append(maxBytes);
        reply(replies.value(url.fileName()));
      };
    }
  };

  // -------------------------------------------------------------------------------------------------------------------

  template <std::size_t Size>
  auto toByteArray(const std::array<std::byte, Size>& bytes) -> QByteArray
  {
    return QByteArray{reinterpret_cast<const char*>(bytes.data()), static_cast<qsizetype>(bytes.size())};
  }

  // -------------------------------------------------------------------------------------------------------------------

#ifdef Q_OS_WIN
  auto writeFile(const QString& path, const QByteArray& content) -> void
  {
    QFile file{path};
    REQUIRE(file.open(QIODevice::WriteOnly));
    REQUIRE(file.write(content) == content.size());
    REQUIRE(file.flush());
  }
#endif
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("update checks require a public key and consent")
{
  QTemporaryDir folder;
  REQUIRE(folder.isValid());
  QSettings settings{folder.filePath(QStringLiteral("updates.ini")), QSettings::IniFormat};
  FakeFetch fake;
  const auto keys = epm::crypto::make_sign_keys();
  REQUIRE(keys.has_value());
  const QString key = QString::fromLatin1(toByteArray(keys->public_key).toHex());
  const QString version = QStringLiteral("0.1.0");

  SECTION("no key disables checks even with consent")
  {
    settings.setValue(QStringLiteral("updates/enabled"), true);
    UpdateChecker updates{settings, {}, version, fake.fetch()};
    CHECK_FALSE(updates.available());
    updates.checkNow();
    CHECK(fake.urls.isEmpty());
  }

  SECTION("invalid key or current version is unavailable")
  {
    UpdateChecker badKey{settings, key.first(63) + QStringLiteral("!"), version, fake.fetch()};
    UpdateChecker badVersion{settings, key, QStringLiteral("0.1"), fake.fetch()};
    CHECK_FALSE(badKey.available());
    CHECK_FALSE(badVersion.available());
  }

  SECTION("consent is stored and only opting in fetches")
  {
    UpdateChecker updates{settings, key, version, fake.fetch()};
    CHECK(updates.available());
    CHECK_FALSE(updates.asked());
    CHECK_FALSE(updates.enabled());
    updates.checkNow();
    CHECK(fake.urls.isEmpty());

    updates.setEnabled(false);
    CHECK(updates.asked());
    CHECK_FALSE(updates.enabled());
    CHECK(settings.value(QStringLiteral("updates/asked")).toBool());
    CHECK(settings.contains(QStringLiteral("updates/enabled")));
    CHECK_FALSE(settings.value(QStringLiteral("updates/enabled")).toBool());
    updates.checkNow();
    CHECK(fake.urls.isEmpty());

    updates.setEnabled(true);
    CHECK(updates.enabled());
    CHECK(settings.value(QStringLiteral("updates/enabled")).toBool());
    CHECK(fake.urls.size() == 1);
  }
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("an update reply after destruction is ignored")
{
  QTemporaryDir folder;
  REQUIRE(folder.isValid());
  QSettings settings{folder.filePath(QStringLiteral("updates.ini")), QSettings::IniFormat};
  const auto keys = epm::crypto::make_sign_keys();
  REQUIRE(keys.has_value());
  const QString key = QString::fromLatin1(toByteArray(keys->public_key).toHex());
  UpdateChecker::Reply pending;
  QList<QUrl> urls;

  {
    UpdateChecker updates{settings, key, QStringLiteral("0.1.0"),
                          [&pending, &urls](const QUrl& url, qint64, UpdateChecker::Reply reply) -> void
                          {
                            urls.append(url);
                            pending = std::move(reply);
                          }};
    updates.setEnabled(true);
    REQUIRE(urls.size() == 1);
    REQUIRE(static_cast<bool>(pending));
  }

  const auto reply = std::move(pending);
  reply(QByteArray{"manifest"});
  CHECK(urls.size() == 1);
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("updates require a newer signed manifest")
{
  QTemporaryDir folder;
  REQUIRE(folder.isValid());
  QSettings settings{folder.filePath(QStringLiteral("updates.ini")), QSettings::IniFormat};
  FakeFetch fake;
  const auto keys = epm::crypto::make_sign_keys();
  REQUIRE(keys.has_value());
  const QString key = QString::fromLatin1(toByteArray(keys->public_key).toHex());
  const QByteArray manifest{"product=EPasswordManager\n"
                            "version=0.2.0\n"
                            "windows-url=https://example.com/update.exe\n"
                            "windows-sha256=0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\n"
                            "windows-size=100\n"
                            "android-url=https://example.com/update.apk\n"
                            "android-sha256=0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\n"
                            "android-size=100\n"
                            "notes=https://example.com/notes\n"};
  const auto bytes = std::as_bytes(std::span{manifest.constData(), static_cast<std::size_t>(manifest.size())});
  const auto signature = epm::crypto::sign(keys->secret.bytes(), bytes);
  REQUIRE(signature.has_value());
  fake.replies.insert(QStringLiteral("manifest"), manifest);
  fake.replies.insert(QStringLiteral("manifest.sig"), toByteArray(*signature));

  SECTION("newer signed version is shown and can be skipped")
  {
    UpdateChecker updates{settings, key, QStringLiteral("0.1.0"), fake.fetch()};
    updates.setEnabled(true);
    CHECK(updates.newVersion() == QStringLiteral("0.2.0"));
    CHECK(updates.notesUrl() == QStringLiteral("https://example.com/notes"));
    REQUIRE(fake.urls.size() == 2);
    CHECK(fake.urls.at(0).fileName() == QStringLiteral("manifest"));
    CHECK(fake.urls.at(1).fileName() == QStringLiteral("manifest.sig"));
    CHECK(fake.limits.at(0) == 4096);
    CHECK(fake.limits.at(1) == 64);

    updates.skip();
    CHECK(settings.value(QStringLiteral("updates/skipped")).toString() == QStringLiteral("0.2.0"));
    CHECK(updates.newVersion().isEmpty());
    CHECK(updates.notesUrl().isEmpty());
    updates.checkNow();
    CHECK(updates.newVersion().isEmpty());
    CHECK(updates.notesUrl().isEmpty());
  }

  SECTION("the current version is not shown")
  {
    UpdateChecker updates{settings, key, QStringLiteral("0.2.0"), fake.fetch()};
    updates.setEnabled(true);
    CHECK(updates.newVersion().isEmpty());
  }

  SECTION("a bad signature is rejected")
  {
    auto corrupted = *signature;
    corrupted.front() ^= std::byte{1};
    fake.replies.insert(QStringLiteral("manifest.sig"), toByteArray(corrupted));
    UpdateChecker updates{settings, key, QStringLiteral("0.1.0"), fake.fetch()};
    updates.setEnabled(true);
    CHECK(updates.newVersion().isEmpty());
  }

  SECTION("a missing signature is rejected")
  {
    fake.replies.insert(QStringLiteral("manifest.sig"), std::nullopt);
    UpdateChecker updates{settings, key, QStringLiteral("0.1.0"), fake.fetch()};
    updates.setEnabled(true);
    CHECK(updates.newVersion().isEmpty());
  }
}

// ---------------------------------------------------------------------------------------------------------------------

#ifdef Q_OS_WIN
TEST_CASE("self-update launches only the verified installer on request")
{
  QTemporaryDir folder;
  REQUIRE(folder.isValid());
  QSettings settings{folder.filePath(QStringLiteral("updates.ini")), QSettings::IniFormat};
  const QDir updatesDir{folder.filePath(QStringLiteral("updates"))};
  REQUIRE(QDir{}.mkpath(updatesDir.absolutePath()));
  const auto oldInstaller = updatesDir.filePath(QStringLiteral("old.exe"));
  writeFile(oldInstaller, QByteArray{"old"});

  FakeFetch fake;
  const auto keys = epm::crypto::make_sign_keys();
  REQUIRE(keys.has_value());
  const QByteArray payload{"signed installer contents"};
  const auto hash = QCryptographicHash::hash(payload, QCryptographicHash::Sha256).toHex();
  const QByteArray manifest = QByteArray{"product=EPasswordManager\n"
                                         "version=0.2.0\n"
                                         "windows-url=https://example.com/remote-name.exe\n"
                                         "windows-sha256="} +
                              hash + "\nwindows-size=" + QByteArray::number(payload.size()) + '\n';
  const auto bytes = std::as_bytes(std::span{manifest.constData(), static_cast<std::size_t>(manifest.size())});
  const auto signature = epm::crypto::sign(keys->secret.bytes(), bytes);
  REQUIRE(signature.has_value());
  auto signatureBytes = toByteArray(*signature);

  auto current = QStringLiteral("0.1.0");
  auto content = payload;
  bool downloadWorks = true;
  bool launchWorks = true;
  bool changeBeforeLaunch = false;
  int expectedDownloads = 1;
  int expectedLaunches = 0;
  int expectedLocks = 0;
  bool expectedQuit = false;

  SECTION("success")
  {
    expectedLaunches = 1;
    expectedLocks = 1;
    expectedQuit = true;
  }

  SECTION("same-size payload with a wrong hash")
  {
    content[0] = 'X';
  }

  SECTION("wrong size")
  {
    content.chop(1);
  }

  SECTION("wrong signature")
  {
    signatureBytes[0] = static_cast<char>(signatureBytes.at(0) ^ 1);
    expectedDownloads = 0;
  }

  SECTION("older offered version")
  {
    current = QStringLiteral("0.3.0");
    expectedDownloads = 0;
  }

  SECTION("download fails after writing the file")
  {
    downloadWorks = false;
  }

  SECTION("launcher fails")
  {
    launchWorks = false;
    expectedLaunches = 1;
    expectedLocks = 1;
  }

  SECTION("installer changes after the initial verification")
  {
    changeBeforeLaunch = true;
    expectedLocks = 1;
  }

  fake.replies.insert(QStringLiteral("manifest"), manifest);
  fake.replies.insert(QStringLiteral("manifest.sig"), signatureBytes);
  UpdateChecker::Done pending;
  QString target;
  int downloads = 0;
  int launches = 0;
  int locks = 0;
  int quits = 0;
  UpdateChecker checker{settings,
                        QString::fromLatin1(toByteArray(keys->public_key).toHex()),
                        current,
                        fake.fetch(),
                        [&](const QUrl& url, qint64 size, const QString& path, UpdateChecker::Progress progress,
                            UpdateChecker::Done done) -> void
                        {
                          ++downloads;
                          CHECK(url.fileName() == QStringLiteral("remote-name.exe"));
                          CHECK(size == payload.size());
                          CHECK(QFileInfo{path}.absolutePath() == updatesDir.absolutePath());
                          CHECK(QFileInfo{path}.fileName() != url.fileName());
                          CHECK(QFileInfo{path}.suffix() == QStringLiteral("exe"));
                          target = path;
                          writeFile(path, content);
                          progress(0.5);
                          pending = std::move(done);
                        },
                        [&](const QString& path, const QStringList& arguments) -> bool
                        {
                          ++launches;
                          CHECK(locks == 1);
                          CHECK(path == target);
                          const QStringList expected{QStringLiteral("/VERYSILENT"), QStringLiteral("/SUPPRESSMSGBOXES"),
                                                     QStringLiteral("/NORESTART"),
                                                     QStringLiteral("/CLOSEAPPLICATIONS")};
                          CHECK(arguments == expected);
                          return launchWorks;
                        },
                        folder.path()};
  QObject::connect(&checker, &UpdateChecker::aboutToInstall, &checker,
                   [&]() -> void
                   {
                     ++locks;
                     if (changeBeforeLaunch)
                     {
                       writeFile(target, QByteArray{payload.size(), 'X'});
                     }
                   });
  QObject::connect(&checker, &UpdateChecker::quitRequested, &checker, [&]() -> void { ++quits; });

  CHECK(checker.canInstall());
  checker.start();
  CHECK_FALSE(QFileInfo::exists(oldInstaller));
  checker.setEnabled(true);
  CHECK(downloads == 0);
  checker.installUpdate();
  REQUIRE(downloads == expectedDownloads);
  if (downloads > 0)
  {
    CHECK(checker.busy());
    CHECK(checker.progress() == 0.5);
    checker.installUpdate();
    CHECK(downloads == 1);
    REQUIRE(pending);
    pending(downloadWorks);
  }
  CHECK(locks == expectedLocks);
  CHECK(launches == expectedLaunches);
  CHECK(quits == (expectedQuit ? 1 : 0));
  if (expectedQuit)
  {
    CHECK(checker.error().isEmpty());
    CHECK(QFileInfo::exists(target));
  }
  else
  {
    CHECK_FALSE(checker.busy());
    CHECK(checker.error().isEmpty() == (downloads == 0));
    CHECK(updatesDir.entryList(QDir::Files | QDir::Hidden | QDir::System).isEmpty());
  }
}
#endif

// ---------------------------------------------------------------------------------------------------------------------
