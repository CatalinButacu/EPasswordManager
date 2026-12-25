#include <epm/app/update_checker.hpp>

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QList>
#include <QNetworkAccessManager>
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

// -------------------------------------------------------------------------------------------------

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

  // -----------------------------------------------------------------------------------------------

  template <std::size_t Size>
  auto toByteArray(const std::array<std::byte, Size>& bytes) -> QByteArray
  {
    return {reinterpret_cast<const char*>(bytes.data()), static_cast<qsizetype>(Size)};
  }

  // -----------------------------------------------------------------------------------------------

  auto publicKeyHex(const std::array<std::byte, 32>& key) -> QString
  {
    const auto bytes = toByteArray(key);
    return QString::fromLatin1(bytes.toHex());
  }

  // -----------------------------------------------------------------------------------------------

  auto bytesOf(const QByteArray& manifest) -> std::span<const std::byte>
  {
    const auto size = static_cast<std::size_t>(manifest.size());
    return std::as_bytes(std::span{manifest.constData(), size});
  }

  // -----------------------------------------------------------------------------------------------

  auto writeFile(const QString& path, const QByteArray& content) -> void
  {
    QFile file{path};
    REQUIRE(file.open(QIODevice::WriteOnly));
    const auto size = content.size();
    REQUIRE(file.write(content) == size);
    REQUIRE(file.flush());
  }

#ifdef Q_OS_WIN
  struct InstallProbe
  {
    const QDir& directory;
    const QByteArray& payload;
    const QByteArray& content;
    bool launchWorks;
    bool changeBeforeLaunch;
    UpdateChecker::Done pending;
    QString target;
    int downloads = 0;
    int launches = 0;
    int locks = 0;
    int quits = 0;

    auto download(const QUrl& url, qint64 size, const QString& path,
                  const UpdateChecker::Progress& progress, UpdateChecker::Done done) -> void
    {
      ++downloads;
      const auto remoteName = url.fileName();
      CHECK(remoteName == QStringLiteral("remote-name.exe"));
      CHECK(size == payload.size());

      const QFileInfo file{path};
      const auto updateFolder = directory.absolutePath();
      CHECK(file.absolutePath() == updateFolder);
      CHECK(file.fileName() != remoteName);
      CHECK(file.suffix() == QStringLiteral("exe"));

      target = path;
      writeFile(path, content);
      progress(0.5);
      pending = std::move(done);
    }

    // ---------------------------------------------------------------------------------------------

    auto launch(const QString& path, const QStringList& arguments) -> bool
    {
      ++launches;
      CHECK(locks == 1);
      CHECK(path == target);
      const QStringList expected{QStringLiteral("/VERYSILENT"),
                                 QStringLiteral("/SUPPRESSMSGBOXES"),
                                 QStringLiteral("/NORESTART"),
                                 QStringLiteral("/CLOSEAPPLICATIONS")};
      CHECK(arguments == expected);

      return launchWorks;
    }

    // ---------------------------------------------------------------------------------------------

    auto lockVault() -> void
    {
      ++locks;
      if (changeBeforeLaunch)
      {
        writeFile(target, QByteArray{payload.size(), 'X'});
      }
    }
  };
#endif

  struct AsyncInstallProbe
  {
    const QByteArray payload{"verified update"};
    QString path;
    UpdateChecker::Done downloaded;
    UpdateChecker::InstallDone installed;
    bool allowed = true;
    int downloads = 0;
    int locks = 0;
    int quits = 0;

    auto download() -> UpdateChecker::Download
    {
      return [this](const QUrl&, qint64, const QString& target, UpdateChecker::Progress,
                    UpdateChecker::Done done) -> void
      {
        ++downloads;
        path = target;
        writeFile(path, payload);
        downloaded = std::move(done);
      };
    }

    // ---------------------------------------------------------------------------------------------

    auto stage(const QString& target, UpdateChecker::InstallDone done) -> void
    {
      CHECK(locks == 1);
      CHECK(target == path);
      CHECK(QFileInfo::exists(path));
      installed = std::move(done);
    }

    // ---------------------------------------------------------------------------------------------

    auto installer() -> UpdateChecker::AsyncInstaller
    {
      return {[this]() -> bool { return allowed; },
              [this](const QString& target, UpdateChecker::InstallDone done) -> void
              { stage(target, std::move(done)); }};
    }

    // ---------------------------------------------------------------------------------------------

    auto observe(UpdateChecker& checker) -> void
    {
      QObject::connect(&checker, &UpdateChecker::aboutToInstall, &checker,
                       [this]() -> void { ++locks; });
      QObject::connect(&checker, &UpdateChecker::quitRequested, &checker,
                       [this]() -> void { ++quits; });
    }
  };

  auto packageManifest(const QByteArray& payload) -> QByteArray
  {
    const auto digest = QCryptographicHash::hash(payload, QCryptographicHash::Sha256);
    const auto hash = digest.toHex();
    const auto size = QByteArray::number(payload.size());
#ifdef Q_OS_ANDROID
    const QByteArray platform{"android"};
    const QByteArray url{"https://example.com/update.apk"};
#else
    const QByteArray platform{"windows"};
    const QByteArray url{"https://example.com/update.exe"};
#endif

    return QByteArray{"product=EPasswordManager\nversion=0.2.0\n"} + platform + "-url=" + url +
        '\n' + platform + "-sha256=" + hash + '\n' + platform + "-size=" + size + '\n';
  }

  // -----------------------------------------------------------------------------------------------

  auto liveFetch(QNetworkAccessManager& network, const QUrl& url, qint64 size)
      -> std::optional<QByteArray>
  {
    QEventLoop loop;
    std::optional<QByteArray> fetched;
    const auto fetch = UpdateChecker::networkFetch(network);

    fetch(url, size, [&](std::optional<QByteArray> reply) -> void
    {
      fetched = std::move(reply);
      loop.quit();
    });
    loop.exec();
    return fetched;
  }

  // -----------------------------------------------------------------------------------------------

  auto liveDownload(QNetworkAccessManager& network, const QUrl& url, qint64 size,
                    const QString& path) -> bool
  {
    QEventLoop loop;
    bool downloaded = false;
    const auto download = UpdateChecker::networkDownload(network);
    const auto ignoreProgress = [](qreal) -> void {};

    download(url, size, path, ignoreProgress, [&](bool success) -> void
    {
      downloaded = success;
      loop.quit();
    });
    loop.exec();
    return downloaded;
  }
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("update checks require a public key and consent")
{
  QTemporaryDir folder;
  REQUIRE(folder.isValid());
  QSettings settings{folder.filePath(QStringLiteral("updates.ini")), QSettings::IniFormat};
  FakeFetch fake;
  const auto keys = epm::crypto::make_sign_keys();
  REQUIRE(keys.has_value());
  const auto key = publicKeyHex(keys->public_key);
  const QString version = QStringLiteral("0.1.0");

  SECTION("no key disables checks even with consent")
  {
    settings.setValue(QStringLiteral("updates/enabled"), true);
    UpdateChecker updates{settings, {}, version, fake.fetch()};
    CHECK_FALSE(updates.available());
    updates.checkNow();
    CHECK(fake.urls.isEmpty());
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("invalid key or current version is unavailable")
  {
    UpdateChecker badKey{settings, key.first(63) + QStringLiteral("!"), version, fake.fetch()};
    UpdateChecker badVersion{settings, key, QStringLiteral("0.1"), fake.fetch()};
    CHECK_FALSE(badKey.available());
    CHECK_FALSE(badVersion.available());
  }

  // -----------------------------------------------------------------------------------------------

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
    const auto asked = settings.value(QStringLiteral("updates/asked"));
    CHECK(asked.toBool());
    CHECK(settings.contains(QStringLiteral("updates/enabled")));
    const auto disabled = settings.value(QStringLiteral("updates/enabled"));
    CHECK_FALSE(disabled.toBool());

    updates.checkNow();
    CHECK(fake.urls.isEmpty());

    updates.setEnabled(true);
    CHECK(updates.enabled());
    const auto enabled = settings.value(QStringLiteral("updates/enabled"));
    CHECK(enabled.toBool());
    CHECK(fake.urls.size() == 1);
  }
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("an update reply after destruction is ignored")
{
  QTemporaryDir folder;
  REQUIRE(folder.isValid());
  QSettings settings{folder.filePath(QStringLiteral("updates.ini")), QSettings::IniFormat};
  const auto keys = epm::crypto::make_sign_keys();
  REQUIRE(keys.has_value());
  const auto key = publicKeyHex(keys->public_key);
  UpdateChecker::Reply pending;
  QList<QUrl> urls;

  {
    const auto holdReply = [&pending, &urls](const QUrl& url, qint64,
                                             UpdateChecker::Reply reply) -> void
    {
      urls.append(url);
      pending = std::move(reply);
    };
    UpdateChecker updates{settings, key, QStringLiteral("0.1.0"), holdReply};

    updates.setEnabled(true);
    REQUIRE(urls.size() == 1);
    REQUIRE(static_cast<bool>(pending));
  }

  const auto reply = std::move(pending);
  reply(QByteArray{"manifest"});
  CHECK(urls.size() == 1);
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("updates require a newer signed manifest")
{
  QTemporaryDir folder;
  REQUIRE(folder.isValid());
  QSettings settings{folder.filePath(QStringLiteral("updates.ini")), QSettings::IniFormat};
  FakeFetch fake;
  const auto keys = epm::crypto::make_sign_keys();
  REQUIRE(keys.has_value());
  const auto key = publicKeyHex(keys->public_key);

  const QByteArray manifest{"product=EPasswordManager\n"
                            "version=0.2.0\n"
                            "windows-url=https://example.com/update.exe\n"
                            "windows-sha256=0123456789abcdef0123456789abcdef"
                            "0123456789abcdef0123456789abcdef\n"
                            "windows-size=100\n"

                            "android-url=https://example.com/update.apk\n"
                            "android-sha256=0123456789abcdef0123456789abcdef"
                            "0123456789abcdef0123456789abcdef\n"
                            "android-size=100\n"
                            "notes=https://example.com/notes\n"};

  const auto signature = epm::crypto::sign(keys->secret.bytes(), bytesOf(manifest));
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

    const auto manifestUrl = fake.urls.at(0);
    const auto signatureUrl = fake.urls.at(1);
    CHECK(manifestUrl.fileName() == QStringLiteral("manifest"));
    CHECK(signatureUrl.fileName() == QStringLiteral("manifest.sig"));
    CHECK(fake.limits.at(0) == 4096);
    CHECK(fake.limits.at(1) == 64);

    updates.skip();
    const auto skipped = settings.value(QStringLiteral("updates/skipped"));
    CHECK(skipped.toString() == QStringLiteral("0.2.0"));
    const auto skippedVersion = updates.newVersion();
    const auto skippedNotes = updates.notesUrl();
    CHECK(skippedVersion.isEmpty());
    CHECK(skippedNotes.isEmpty());

    updates.checkNow();
    const auto refreshedVersion = updates.newVersion();
    const auto refreshedNotes = updates.notesUrl();
    CHECK(refreshedVersion.isEmpty());
    CHECK(refreshedNotes.isEmpty());
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("the current version is not shown")
  {
    UpdateChecker updates{settings, key, QStringLiteral("0.2.0"), fake.fetch()};
    updates.setEnabled(true);
    const auto offered = updates.newVersion();
    CHECK(offered.isEmpty());
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("a bad signature is rejected")
  {
    auto corrupted = *signature;
    corrupted.front() ^= std::byte{1};
    fake.replies.insert(QStringLiteral("manifest.sig"), toByteArray(corrupted));
    UpdateChecker updates{settings, key, QStringLiteral("0.1.0"), fake.fetch()};
    updates.setEnabled(true);
    const auto offered = updates.newVersion();
    CHECK(offered.isEmpty());
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("a missing signature is rejected")
  {
    fake.replies.insert(QStringLiteral("manifest.sig"), std::nullopt);
    UpdateChecker updates{settings, key, QStringLiteral("0.1.0"), fake.fetch()};
    updates.setEnabled(true);
    const auto offered = updates.newVersion();
    CHECK(offered.isEmpty());
  }
}

// -------------------------------------------------------------------------------------------------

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
  const auto digest = QCryptographicHash::hash(payload, QCryptographicHash::Sha256);
  const auto hash = digest.toHex();
  const auto size = QByteArray::number(payload.size());

  const QByteArray manifest = QByteArray{"product=EPasswordManager\n"
                                         "version=0.2.0\n"
                                         "windows-url=https://example.com/remote-name.exe\n"
                                         "windows-sha256="} +
                              hash + "\nwindows-size=" + size + '\n';
  const auto signature = epm::crypto::sign(keys->secret.bytes(), bytesOf(manifest));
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

  // -----------------------------------------------------------------------------------------------

  SECTION("same-size payload with a wrong hash")
  {
    content[0] = 'X';
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("wrong size")
  {
    content.chop(1);
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("wrong signature")
  {
    signatureBytes[0] = static_cast<char>(signatureBytes.at(0) ^ 1);
    expectedDownloads = 0;
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("older offered version")
  {
    current = QStringLiteral("0.3.0");
    expectedDownloads = 0;
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("download fails after writing the file")
  {
    downloadWorks = false;
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("launcher fails")
  {
    launchWorks = false;
    expectedLaunches = 1;
    expectedLocks = 1;
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("installer changes after the initial verification")
  {
    changeBeforeLaunch = true;
    expectedLocks = 1;
  }

  fake.replies.insert(QStringLiteral("manifest"), manifest);
  fake.replies.insert(QStringLiteral("manifest.sig"), signatureBytes);
  InstallProbe probe{updatesDir, payload, content, launchWorks, changeBeforeLaunch, {}, {}};
  const auto download = [&probe](const QUrl& url, qint64 bytes, const QString& path,
                                 UpdateChecker::Progress progress, UpdateChecker::Done done) -> void
  { probe.download(url, bytes, path, progress, std::move(done)); };
  const auto launch = [&probe](const QString& path, const QStringList& arguments) -> bool
  { return probe.launch(path, arguments); };

  const auto key = publicKeyHex(keys->public_key);
  UpdateChecker checker{settings, key, current, fake.fetch(), download, launch, folder.path()};

  QObject::connect(&checker, &UpdateChecker::aboutToInstall, &checker,
                   [&probe]() -> void { probe.lockVault(); });
  QObject::connect(&checker, &UpdateChecker::quitRequested, &checker,
                   [&probe]() -> void { ++probe.quits; });

  CHECK(checker.canInstall());
  checker.start();
  CHECK_FALSE(QFileInfo::exists(oldInstaller));
  checker.setEnabled(true);
  CHECK(probe.downloads == 0);
  checker.installUpdate();
  REQUIRE(probe.downloads == expectedDownloads);

  if (probe.downloads > 0)
  {
    CHECK(checker.busy());
    CHECK(checker.progress() == 0.5);
    checker.installUpdate();
    CHECK(probe.downloads == 1);
    REQUIRE(probe.pending);
    probe.pending(downloadWorks);
  }

  CHECK(probe.locks == expectedLocks);
  CHECK(probe.launches == expectedLaunches);
  CHECK(probe.quits == (expectedQuit ? 1 : 0));

  if (expectedQuit)
  {
    const auto error = checker.error();
    CHECK(error.isEmpty());
    CHECK(QFileInfo::exists(probe.target));
  }
  else
  {
    CHECK_FALSE(checker.busy());
    const auto error = checker.error();
    CHECK(error.isEmpty() == (probe.downloads == 0));

    const auto files = updatesDir.entryList(QDir::Files | QDir::Hidden | QDir::System);
    CHECK(files.isEmpty());
  }
}
#endif

// -------------------------------------------------------------------------------------------------

TEST_CASE("asynchronous update installation reports final results without quitting")
{
  QTemporaryDir folder;
  REQUIRE(folder.isValid());
  QSettings settings{folder.filePath(QStringLiteral("updates.ini")), QSettings::IniFormat};
  AsyncInstallProbe probe;
  FakeFetch fake;
  const auto manifest = packageManifest(probe.payload);
  const auto keys = epm::crypto::make_sign_keys();
  REQUIRE(keys.has_value());

  const auto signature = epm::crypto::sign(keys->secret.bytes(), bytesOf(manifest));
  REQUIRE(signature.has_value());
  fake.replies.insert(QStringLiteral("manifest"), manifest);
  fake.replies.insert(QStringLiteral("manifest.sig"), toByteArray(*signature));
  UpdateChecker checker{settings, publicKeyHex(keys->public_key), QStringLiteral("0.1.0"),
                        fake.fetch(), probe.download(), {}, folder.path(), probe.installer()};
  probe.observe(checker);
  checker.setEnabled(true);

  SECTION("permission missing before download leaves the vault unlocked")
  {
    probe.allowed = false;
    checker.installUpdate();
    CHECK(probe.downloads == 0);
    CHECK(probe.locks == 0);
    CHECK_FALSE(checker.busy());
    const auto error = checker.error();
    CHECK_FALSE(error.isEmpty());
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("permission revoked during download prevents locking or installing")
  {
    checker.installUpdate();
    REQUIRE(probe.downloaded);
    probe.allowed = false;
    probe.downloaded(true);
    CHECK(probe.locks == 0);
    CHECK_FALSE(probe.installed);
    CHECK_FALSE(checker.busy());

    const auto error = checker.error();
    CHECK_FALSE(error.isEmpty());
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("only a final result ends the installation")
  {
    checker.installUpdate();
    REQUIRE(probe.downloaded);
    probe.downloaded(true);
    REQUIRE(probe.installed);
    CHECK(probe.path.endsWith(QStringLiteral(".apk")));
    CHECK_FALSE(QFileInfo::exists(probe.path));
    CHECK(checker.busy());

    checker.installUpdate();
    CHECK(probe.downloads == 1);

    SECTION("success")
    {
      probe.installed(UpdateChecker::InstallResult::success);
      const auto version = checker.newVersion();
      const auto error = checker.error();
      CHECK(version.isEmpty());
      CHECK(error.isEmpty());
      CHECK_FALSE(checker.busy());
    }

    // ---------------------------------------------------------------------------------------------

    SECTION("cancel")
    {
      probe.installed(UpdateChecker::InstallResult::cancelled);
      CHECK(checker.error() == QStringLiteral("The update was cancelled."));
      CHECK_FALSE(checker.busy());
      checker.installUpdate();
      CHECK(probe.downloads == 2);
    }

    // ---------------------------------------------------------------------------------------------

    SECTION("failure")
    {
      probe.installed(UpdateChecker::InstallResult::failed);
      CHECK(checker.error() == QStringLiteral("Android could not install the update."));
      CHECK_FALSE(checker.busy());
      const auto version = checker.newVersion();
      CHECK_FALSE(version.isEmpty());
    }
  }
  CHECK(probe.quits == 0);
}

// -------------------------------------------------------------------------------------------------

// A release download is redirected to another host. This checks both network functions against it.
TEST_CASE("live release download follows the redirect", "[live-download]")
{
  const auto address = qEnvironmentVariable("EPM_LIVE_DOWNLOAD_URL");
  const auto sizeText = qEnvironmentVariable("EPM_LIVE_DOWNLOAD_SIZE");
  const auto size = sizeText.toLongLong();
  if (address.isEmpty() || size <= 0)
  {
    SKIP("Set EPM_LIVE_DOWNLOAD_URL and EPM_LIVE_DOWNLOAD_SIZE to run the live download test.");
  }

  int argc = 0;
  const QCoreApplication application{argc, nullptr};
  QNetworkAccessManager network;
  const QTemporaryDir folder;
  REQUIRE(folder.isValid());

  const QUrl url{address};
  const auto fetched = liveFetch(network, url, size);
  REQUIRE(fetched.has_value());
  const auto fetchedSize = fetched->size();
  CHECK(fetchedSize == size);

  const auto path = folder.filePath(QStringLiteral("download.bin"));
  const bool downloaded = liveDownload(network, url, size, path);
  CHECK(downloaded);
  const QFileInfo info{path};
  const auto savedSize = info.size();
  CHECK(savedSize == size);
}
