#include <epm/app/update_checker.hpp>

#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QProcess>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QVariant>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <limits>
#include <span>
#include <string_view>
#include <utility>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

import epm.update;

using epm::app::UpdateChecker;

// -------------------------------------------------------------------------------------------------

namespace
{
  auto isHexDigit(char ch) -> bool
  {
    return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') || (ch >= 'A' && ch <= 'F');
  }

  // -----------------------------------------------------------------------------------------------

  auto isHttps(const QUrl& url) -> bool
  {
    if (!url.isValid())
    {
      return false;
    }
    const auto scheme = url.scheme();
    if (scheme != QStringLiteral("https"))
    {
      return false;
    }
    const auto host = url.host();
    return !host.isEmpty();
  }

  // -----------------------------------------------------------------------------------------------

  auto isLoopbackHttp(const QUrl& url) -> bool
  {
    if (!url.isValid())
    {
      return false;
    }
    const auto scheme = url.scheme();
    if (scheme != QStringLiteral("http") || url.host() != QStringLiteral("127.0.0.1"))
    {
      return false;
    }
    const auto port = url.port();
    if (port <= 0)
    {
      return false;
    }

    const auto authority = url.authority();
    return !authority.contains(QLatin1Char('@'));
  }

  // -----------------------------------------------------------------------------------------------

  auto isUpdateUrl(const QUrl& url) -> bool
  {
    const bool https = isHttps(url);
    return https || (EPM_UPDATE_ALLOW_LOOPBACK && isLoopbackHttp(url));
  }

  // -----------------------------------------------------------------------------------------------

  auto checkRedirect(QNetworkReply& response, const QUrl& target) -> void
  {
    const auto source = response.url();
    if (!isHttps(source.resolved(target)))
    {
      response.abort();
    }
  }

  // -----------------------------------------------------------------------------------------------

  auto get(QNetworkAccessManager& network, const QUrl& url) -> QNetworkReply*
  {
    QNetworkRequest request{url};
    request.setRawHeader("User-Agent", "EPasswordManager");
    request.setTransferTimeout(30'000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);

    auto* response = network.get(request);
    QObject::connect(response, &QNetworkReply::redirected, response,
                     [response](const QUrl& target) -> void { checkRedirect(*response, target); });
    return response;
  }

  // -----------------------------------------------------------------------------------------------

  auto succeeded(const QNetworkReply& response, const QUrl& original) -> bool
  {
    if (response.error() != QNetworkReply::NoError)
    {
      return false;
    }
    const auto url = response.url();
    if (url != original && !isHttps(response.url()))
    {
      return false;
    }
    const auto status = response.attribute(QNetworkRequest::HttpStatusCodeAttribute);
    return status.toInt() == 200;
  }

  // -----------------------------------------------------------------------------------------------

  auto matchesInstaller(const QString& path, qint64 size, const QByteArray& sha256) -> bool
  {
    const QFileInfo info{path};
    QFile file{path};
    const bool symlink = info.isSymLink();
    if (symlink || !info.isFile())
    {
      return false;
    }

    const bool opened = file.open(QIODevice::ReadOnly);
    if (!opened || file.size() != size)
    {
      return false;
    }

    QCryptographicHash hash{QCryptographicHash::Sha256};
    std::array<char, 64 * 1024> buffer;
    for (qint64 remaining = size; remaining > 0;)
    {
      const auto capacity = static_cast<qint64>(buffer.size());
      const qint64 count = file.read(buffer.data(), std::min(remaining, capacity));
      if (count <= 0)
      {
        return false;
      }

      hash.addData(QByteArrayView{buffer.data(), count});
      remaining -= count;
    }

    const bool atEnd = file.atEnd();
    return atEnd && hash.result() == sha256;
  }

  // -----------------------------------------------------------------------------------------------

  auto safeDirectory(const QString& path) -> bool
  {
    const QFileInfo info{path};
    const bool directory = info.isDir();
    if (!directory || info.isSymLink())
    {
      return false;
    }
    return !info.isJunction();
  }

  // -----------------------------------------------------------------------------------------------

  auto installerExists(const QString& path) -> bool
  {
    const bool exists = QFileInfo::exists(path);
    return exists || QFileInfo{path}.isSymLink();
  }

  // -----------------------------------------------------------------------------------------------

  auto removeInstaller(const QString& path) -> void
  {
    if (path.isEmpty())
    {
      return;
    }
    const bool removed = QFile::remove(path);
    if (!removed && installerExists(path))
    {
      qWarning("Could not remove an update installer.");
    }
  }

  // -----------------------------------------------------------------------------------------------

  struct InstallerFile
  {
    QString path;
    bool keep = false;

    InstallerFile() = default;
    InstallerFile(const InstallerFile&) = delete;
    InstallerFile(InstallerFile&&) = delete;
    auto operator=(const InstallerFile&) -> InstallerFile& = delete;
    auto operator=(InstallerFile&&) -> InstallerFile& = delete;

    ~InstallerFile()
    {
      if (!keep)
      {
        removeInstaller(path);
      }
    }
  };

  // -----------------------------------------------------------------------------------------------

  auto launchVerified(const QString& path, qint64 size, const QByteArray& sha256,
                      const UpdateChecker::Launcher& launcher) -> QString
  {
#ifdef Q_OS_WIN
    const auto nativeSeparators = QDir::toNativeSeparators(path);
    const auto nativePath = nativeSeparators.toStdWString();
    const HANDLE handle = CreateFileW(nativePath.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                      OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE)
    {
      return UpdateChecker::tr("Could not verify the update installer before launching it.");
    }
    const std::unique_ptr<void, decltype(&CloseHandle)> holdFile{handle, &CloseHandle};
#endif

    if (!matchesInstaller(path, size, sha256))
    {
      return UpdateChecker::tr("The update installer changed before it could be launched.");
    }
    const QStringList arguments{QStringLiteral("/VERYSILENT"), QStringLiteral("/SUPPRESSMSGBOXES"),
                                QStringLiteral("/NORESTART"), QStringLiteral("/CLOSEAPPLICATIONS")};
    const bool launched = launcher(path, arguments);
    return launched ? QString{} : UpdateChecker::tr("Could not launch the update installer.");
  }

  // -----------------------------------------------------------------------------------------------

  auto bytesOf(const QByteArray& data) -> std::span<const std::byte>
  {
    return std::as_bytes(std::span{data.constData(), static_cast<std::size_t>(data.size())});
  }

  // -----------------------------------------------------------------------------------------------

  auto finishFetch(QNetworkReply& response, const QUrl& url, qint64 limit,
                   const UpdateChecker::Reply& reply) -> void
  {
    response.deleteLater();
    const bool ok = succeeded(response, url);
    if (!ok || response.bytesAvailable() > limit)
    {
      reply(std::nullopt);
      return;
    }
    reply(response.readAll());
  }

  // -----------------------------------------------------------------------------------------------

  auto fetchManifestPart(QNetworkAccessManager& network, const QUrl& url, qint64 limit,
                          UpdateChecker::Reply reply) -> void
  {
    if (!isUpdateUrl(url) || limit < 0)
    {
      reply(std::nullopt);
      return;
    }

    auto* response = get(network, url);
    if (limit < std::numeric_limits<qint64>::max())
    {
      response->setReadBufferSize(limit + 1);
    }

    QObject::connect(response, &QNetworkReply::readyRead, response,
                     [response, limit]() -> void
                     {
                       if (response->bytesAvailable() > limit)
                       {
                         response->abort();
                       }
                     });
    QObject::connect(response, &QNetworkReply::finished, response,
                     [response, url, limit, reply = std::move(reply)]() -> void
                     { finishFetch(*response, url, limit, reply); });
  }

  struct DownloadStream
  {
    QNetworkReply* response;
    std::shared_ptr<QSaveFile> file;
    qint64 size;
    std::shared_ptr<qint64> written;
    UpdateChecker::Progress progress;

    auto drain() const -> bool
    {
      bool wrote = false;
      std::array<char, 64 * 1024> buffer;
      while (response->bytesAvailable() > 0)
      {
        const qint64 count = response->read(buffer.data(), buffer.size());
        if (count <= 0 || count > size - *written || file->write(buffer.data(), count) != count)
        {
          return false;
        }
        *written += count;
        wrote = true;
      }

      if (wrote)
      {
        progress(static_cast<qreal>(*written) / static_cast<qreal>(size));
      }
      return true;
    }

    // ---------------------------------------------------------------------------------------------

    auto finish(const QUrl& url, const QString& path, const UpdateChecker::Done& done) const -> void
    {
      response->deleteLater();
      const bool accepted = succeeded(*response, url);
      const bool readAll = accepted && drain();
      const bool saved = readAll && *written == size && file->commit();
      if (!saved)
      {
        if (file->isOpen())
        {
          file->cancelWriting();
          static_cast<void>(file->commit());
        }

        removeInstaller(path);
      }
      done(saved);
    }
  };

  auto downloadToFile(QNetworkAccessManager& network, const QUrl& url, qint64 size,
                      const QString& path, UpdateChecker::Progress progress,
                      UpdateChecker::Done done) -> void
  {
    auto file = std::make_shared<QSaveFile>(path);
    const bool validUrl = isUpdateUrl(url);
    if (!validUrl || size <= 0 || !file->open(QIODevice::WriteOnly))
    {
      removeInstaller(path);
      done(false);
      return;
    }

    auto* response = get(network, url);
    response->setReadBufferSize(64 * 1024);
    const DownloadStream stream{response, file, size, std::make_shared<qint64>(0),
                                std::move(progress)};

    QObject::connect(response, &QNetworkReply::readyRead, response,
                     [response, stream]() -> void
                     {
                       if (!stream.drain())
                       {
                         response->abort();
                       }
                     });

    QObject::connect(response, &QNetworkReply::finished, response,
                     [url, path, stream, done = std::move(done)]() -> void
                     { stream.finish(url, path, done); });
  }

  // -----------------------------------------------------------------------------------------------

  auto prepareDirectory(const QString& path) -> bool
  {
    if (path.isEmpty())
    {
      return false;
    }
    const bool created = QDir{}.mkpath(path);
    return created && safeDirectory(path);
  }

  // -----------------------------------------------------------------------------------------------

  auto downloadFailure(bool downloaded) -> QString
  {
    if (downloaded)
    {
      return UpdateChecker::tr("The update installer did not match the signed manifest.");
    }
    return UpdateChecker::tr("Could not download the update installer.");
  }

  // -----------------------------------------------------------------------------------------------

  auto versionLabel(const epm::update::Version& version) -> QString
  {
    const auto prefix = QStringLiteral("%1.%2.%3").arg(version.major);
    const auto withMinor = prefix.arg(version.minor);
    return withMinor.arg(version.patch);
  }

  // -----------------------------------------------------------------------------------------------

  auto validUpdateUrls(const QUrl& download, const QUrl& notes, std::string_view notesText) -> bool
  {
    if (!isUpdateUrl(download))
    {
      return false;
    }
    const bool hasNotes = !notesText.empty();
    return !hasNotes || isUpdateUrl(notes);
  }
}

struct UpdateChecker::State
{
  using Checker = QPointer<UpdateChecker>;
  using Payload = std::optional<QByteArray>;
  using InstallerTarget = std::shared_ptr<InstallerFile>;

  std::array<std::byte, 32> publicKey;
  epm::update::Version current;

  static auto receiveManifest(const Checker& self, const QUrl& url, Payload manifest) -> void;
  static auto receiveSignature(const Checker& self, const QByteArray& manifest, Payload signature)
      -> void;
  static auto installProgress(const Checker& self, qreal value) -> void;
  static auto startInstall(UpdateChecker& checker, InstallerTarget target) -> void;
  static auto finishInstall(const Checker& self, InstallerTarget file, const QString& path,
                            qint64 size, const QByteArray& sha256, bool downloaded) -> void;
};

UpdateChecker::UpdateChecker(QSettings& settings, QString publicKeyHex, QString currentVersion,
                             Fetch fetch, Download download, Launcher launcher,
                             QString dataLocation)
    : settings_{settings}, fetch_{std::move(fetch)}, download_{std::move(download)},
      launcher_{std::move(launcher)}
{
  if (!launcher_)
  {
    launcher_ = [](const QString& path, const QStringList& arguments) -> bool
    {
      return QProcess::startDetached(path, arguments);
    };
  }
  if (dataLocation.isEmpty())
  {
    dataLocation = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
  }
  if (!dataLocation.isEmpty())
  {
    updatesPath_ = QDir{dataLocation}.absoluteFilePath(QStringLiteral("updates"));
  }

  const QByteArray hex = publicKeyHex.toLatin1();
  const QByteArray versionText = currentVersion.toUtf8();
  const auto versionSize = static_cast<std::size_t>(versionText.size());
  const std::string_view version{versionText.constData(), versionSize};
  const auto current = epm::update::parse_version(version);
  const bool canDecodeKey = current && hex.size() == 64;
  if (canDecodeKey && std::ranges::all_of(hex, isHexDigit))
  {
    const QByteArray key = QByteArray::fromHex(hex);

    state_ = std::make_unique<State>();
    std::ranges::copy(bytesOf(key), state_->publicKey.begin());
    state_->current = *current;
  }

  timer_.setInterval(std::chrono::hours{24});
  connect(&timer_, &QTimer::timeout, this, &UpdateChecker::checkNow);
}

// -------------------------------------------------------------------------------------------------

UpdateChecker::~UpdateChecker() = default;

// -------------------------------------------------------------------------------------------------

auto UpdateChecker::networkFetch(QNetworkAccessManager& network) -> Fetch
{
  return [&network](const QUrl& url, qint64 maxBytes, Reply reply) -> void
  { fetchManifestPart(network, url, maxBytes, std::move(reply)); };
}

// -------------------------------------------------------------------------------------------------

auto UpdateChecker::networkDownload(QNetworkAccessManager& network) -> Download
{
  return [&network](const QUrl& url, qint64 size, const QString& path, Progress progress,
                    Done done) -> void
  { downloadToFile(network, url, size, path, std::move(progress), std::move(done)); };
}

// -------------------------------------------------------------------------------------------------

auto UpdateChecker::available() const -> bool
{
  return state_ != nullptr;
}

// -------------------------------------------------------------------------------------------------

auto UpdateChecker::asked() const -> bool
{
  const auto value = settings_.value(QStringLiteral("updates/asked"));
  return value.toBool();
}

// -------------------------------------------------------------------------------------------------

auto UpdateChecker::enabled() const -> bool
{
  const auto value = settings_.value(QStringLiteral("updates/enabled"));
  return value.toBool();
}

// -------------------------------------------------------------------------------------------------

auto UpdateChecker::newVersion() const -> QString
{
  return newVersion_;
}

// -------------------------------------------------------------------------------------------------

auto UpdateChecker::notesUrl() const -> QString
{
  return notesUrl_.toString();
}

// -------------------------------------------------------------------------------------------------

auto UpdateChecker::canInstall() const -> bool
{
#ifdef Q_OS_WIN
  return true;
#else
  return false;
#endif
}

// -------------------------------------------------------------------------------------------------

auto UpdateChecker::busy() const -> bool
{
  return busy_;
}

// -------------------------------------------------------------------------------------------------

auto UpdateChecker::progress() const -> qreal
{
  return progress_;
}

// -------------------------------------------------------------------------------------------------

auto UpdateChecker::error() const -> QString
{
  return error_;
}

// -------------------------------------------------------------------------------------------------

auto UpdateChecker::setEnabled(bool on) -> void
{
  settings_.setValue(QStringLiteral("updates/asked"), true);
  settings_.setValue(QStringLiteral("updates/enabled"), on);
  const QPointer<UpdateChecker> self{this};
  emit settingsChanged();
  if (on && self)
  {
    self->checkNow();
  }
}

// -------------------------------------------------------------------------------------------------

auto UpdateChecker::checkNow() -> void
{
  const bool configured = available();
  if (!configured || !enabled())
  {
    return;
  }

  const State::Checker self{this};
  const QUrl manifestUrl{QStringLiteral(EPM_UPDATE_BASE_URL) + QStringLiteral("/manifest"),
                         QUrl::StrictMode};
  fetch_(manifestUrl, 4096,
         [self, manifestUrl](State::Payload manifest) -> void
         { State::receiveManifest(self, manifestUrl, std::move(manifest)); });
}

// -------------------------------------------------------------------------------------------------

auto UpdateChecker::State::receiveManifest(const Checker& self, const QUrl& url, Payload manifest)
    -> void
{
  if (!self || !manifest || !self->enabled())
  {
    return;
  }

  const QUrl signatureUrl{url.toString() + QStringLiteral(".sig")};
  self->fetch_(signatureUrl, 64,
               [self, manifest = std::move(*manifest)](Payload signature) -> void
               { receiveSignature(self, manifest, std::move(signature)); });
}

// -------------------------------------------------------------------------------------------------

auto UpdateChecker::State::receiveSignature(const Checker& self, const QByteArray& manifest,
                                            Payload signature) -> void
{
  if (self && signature && self->enabled())
  {
    self->acceptUpdate(manifest, *signature);
  }
}

// -------------------------------------------------------------------------------------------------

auto UpdateChecker::acceptUpdate(const QByteArray& manifest, const QByteArray& signature) -> void
{
  if (busy_)
  {
    return;
  }

#ifdef Q_OS_ANDROID
  constexpr auto platform = epm::update::Platform::android;
#else
  constexpr auto platform = epm::update::Platform::windows;
#endif
  const auto result = epm::update::check(bytesOf(manifest), bytesOf(signature), state_->publicKey,
                                        state_->current, platform, EPM_UPDATE_ALLOW_LOOPBACK);
  if (!result || !*result)
  {
    return;
  }

  const auto& update = **result;
  const auto text = versionLabel(update.version);
  const auto skipped = settings_.value(QStringLiteral("updates/skipped"));
  if (text == skipped.toString())
  {
    return;
  }

  const QUrl download{QString::fromStdString(update.url), QUrl::StrictMode};
  const QUrl notes{QString::fromStdString(update.notes), QUrl::StrictMode};
  if (!validUpdateUrls(download, notes, update.notes))
  {
    return;
  }

  newVersion_ = text;
  downloadUrl_ = download;
  notesUrl_ = notes;
  size_ = static_cast<qint64>(update.size);
  sha256_ = QByteArray::fromHex(QByteArray::fromStdString(update.sha256));

  emit updateChanged();
}

// -------------------------------------------------------------------------------------------------

auto UpdateChecker::skip() -> void
{
  if (busy_)
  {
    return;
  }

  settings_.setValue(QStringLiteral("updates/skipped"), newVersion_);
  newVersion_.clear();
  downloadUrl_.clear();
  notesUrl_.clear();
  error_.clear();
  progress_ = 0;

  emit updateChanged();
  emit installChanged();
}

// -------------------------------------------------------------------------------------------------

auto UpdateChecker::openDownload() const -> void
{
  if (!downloadUrl_.isEmpty())
  {
    QDesktopServices::openUrl(downloadUrl_);
  }
}

// -------------------------------------------------------------------------------------------------

auto UpdateChecker::openNotes() const -> void
{
  if (!notesUrl_.isEmpty())
  {
    QDesktopServices::openUrl(notesUrl_);
  }
}

// -------------------------------------------------------------------------------------------------

auto UpdateChecker::start() -> void
{
  const bool supported = canInstall();
  if (supported && safeDirectory(updatesPath_))
  {
    const QDir updates{updatesPath_};
    for (const auto& name : updates.entryList(QDir::Files | QDir::Hidden | QDir::System))
    {
      removeInstaller(updates.filePath(name));
    }
  }
  timer_.start();
  checkNow();
}

// -------------------------------------------------------------------------------------------------

auto UpdateChecker::State::finishInstall(const Checker& self, InstallerTarget file,
                                         const QString& path, qint64 size,
                                         const QByteArray& sha256, bool downloaded) -> void
{
  if (!self || !file)
  {
    return;
  }
  if (!downloaded || !matchesInstaller(path, size, sha256))
  {
    file.reset();
    self->installFailed(downloadFailure(downloaded));
    return;
  }

  emit self->aboutToInstall();
  if (!self)
  {
    return;
  }

  const QString error = launchVerified(path, size, sha256, self->launcher_);
  if (!error.isEmpty())
  {
    file.reset();
    if (self)
    {
      self->installFailed(error);
    }
    return;
  }

  file->keep = true;
  if (self)
  {
    emit self->quitRequested();
  }
}

// -------------------------------------------------------------------------------------------------

auto UpdateChecker::State::installProgress(const Checker& self, qreal value) -> void
{
  if (self && self->busy_)
  {
    self->progress_ = std::clamp(value, qreal{0}, qreal{1});
    emit self->installChanged();
  }
}

// -------------------------------------------------------------------------------------------------

auto UpdateChecker::State::startInstall(UpdateChecker& checker, InstallerTarget target) -> void
{
  const QString path = target->path;
  checker.busy_ = true;
  const Checker self{&checker};
  emit checker.installChanged();
  if (!self)
  {
    return;
  }

  checker.download_(
      checker.downloadUrl_, checker.size_, path,
      [self](qreal value) -> void { installProgress(self, value); },
      [self, target = std::move(target), path, size = checker.size_,
       sha256 = checker.sha256_](bool downloaded) mutable -> void
      { finishInstall(self, std::move(target), path, size, sha256, downloaded); });
}

// -------------------------------------------------------------------------------------------------

auto UpdateChecker::installUpdate() -> void
{
  const bool supported = canInstall();
  if (!supported || busy_ || downloadUrl_.isEmpty())
  {
    return;
  }
  if (!enabled())
  {
    return;
  }

  error_.clear();
  progress_ = 0;
  if (!download_ || !prepareDirectory(updatesPath_))
  {
    installFailed(tr("Could not prepare the update download."));
    return;
  }

  auto target = std::make_shared<InstallerFile>();
  {
    QTemporaryFile temporary{QDir{updatesPath_}.filePath(QStringLiteral("update.XXXXXX.exe"))};
    if (!temporary.open())
    {
      installFailed(tr("Could not create the update installer file."));
      return;
    }
    target->path = temporary.fileName();
    temporary.setAutoRemove(false);
  }
  State::startInstall(*this, std::move(target));
}

// -------------------------------------------------------------------------------------------------

auto UpdateChecker::installFailed(QString message) -> void
{
  error_ = std::move(message);
  busy_ = false;
  emit installChanged();
}

// -------------------------------------------------------------------------------------------------
