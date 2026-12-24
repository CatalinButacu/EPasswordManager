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

// ---------------------------------------------------------------------------------------------------------------------

struct UpdateChecker::State
{
  std::array<std::byte, 32> publicKey;
  epm::update::Version current;
};

// ---------------------------------------------------------------------------------------------------------------------

namespace
{
  auto isHexDigit(char ch) -> bool
  {
    return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') || (ch >= 'A' && ch <= 'F');
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto isHttps(const QUrl& url) -> bool
  {
    return url.isValid() && url.scheme() == QStringLiteral("https") && !url.host().isEmpty();
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto isUpdateUrl(const QUrl& url) -> bool
  {
    return isHttps(url) ||
           (EPM_UPDATE_ALLOW_LOOPBACK && url.isValid() && url.scheme() == QStringLiteral("http") &&
            url.host() == QStringLiteral("127.0.0.1") && url.port() > 0 && !url.authority().contains(QLatin1Char('@')));
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto get(QNetworkAccessManager& network, const QUrl& url) -> QNetworkReply*
  {
    QNetworkRequest request{url};
    request.setRawHeader("User-Agent", "EPasswordManager");
    request.setTransferTimeout(30'000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);

    auto* response = network.get(request);
    QObject::connect(response, &QNetworkReply::redirected, response,
                     [response](const QUrl& target) -> void
                     {
                       if (!isHttps(response->url().resolved(target)))
                       {
                         response->abort();
                       }
                     });
    return response;
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto succeeded(const QNetworkReply& response, const QUrl& original) -> bool
  {
    return response.error() == QNetworkReply::NoError && (response.url() == original || isHttps(response.url())) &&
           response.attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 200;
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto matchesInstaller(const QString& path, qint64 size, const QByteArray& sha256) -> bool
  {
    const QFileInfo info{path};
    QFile file{path};
    if (info.isSymLink() || !info.isFile() || !file.open(QIODevice::ReadOnly) || file.size() != size)
    {
      return false;
    }

    QCryptographicHash hash{QCryptographicHash::Sha256};
    std::array<char, 64 * 1024> buffer;
    for (qint64 remaining = size; remaining > 0;)
    {
      const qint64 count = file.read(buffer.data(), std::min(remaining, static_cast<qint64>(buffer.size())));
      if (count <= 0)
      {
        return false;
      }
      hash.addData(QByteArrayView{buffer.data(), count});
      remaining -= count;
    }
    return file.atEnd() && hash.result() == sha256;
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto safeDirectory(const QString& path) -> bool
  {
    const QFileInfo info{path};
    return info.isDir() && !info.isSymLink() && !info.isJunction();
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto removeInstaller(const QString& path) -> void
  {
    if (!path.isEmpty() && !QFile::remove(path) && (QFileInfo::exists(path) || QFileInfo{path}.isSymLink()))
    {
      qWarning("Could not remove an update installer.");
    }
  }

  // -------------------------------------------------------------------------------------------------------------------

  struct InstallerFile
  {
    QString path;
    bool keep = false;

    ~InstallerFile()
    {
      if (!keep)
      {
        removeInstaller(path);
      }
    }
  };

  // -------------------------------------------------------------------------------------------------------------------

  auto launchVerified(const QString& path, qint64 size, const QByteArray& sha256,
                      const UpdateChecker::Launcher& launcher) -> QString
  {
#ifdef Q_OS_WIN
    const auto nativePath = QDir::toNativeSeparators(path).toStdWString();
    const HANDLE handle = CreateFileW(nativePath.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                      FILE_ATTRIBUTE_NORMAL, nullptr);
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
    return launcher(path, arguments) ? QString{} : UpdateChecker::tr("Could not launch the update installer.");
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto bytesOf(const QByteArray& data) -> std::span<const std::byte>
  {
    return std::as_bytes(std::span{data.constData(), static_cast<std::size_t>(data.size())});
  }
}

// ---------------------------------------------------------------------------------------------------------------------

UpdateChecker::UpdateChecker(QSettings& settings, QString publicKeyHex, QString currentVersion, Fetch fetch,
                             Download download, Launcher launcher, QString dataLocation)
    : settings_{settings}, fetch_{std::move(fetch)}, download_{std::move(download)}, launcher_{std::move(launcher)}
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
  const std::string_view version{versionText.constData(), static_cast<std::size_t>(versionText.size())};
  const auto current = epm::update::parse_version(version);
  if (current && hex.size() == 64 && std::ranges::all_of(hex, isHexDigit))
  {
    const QByteArray key = QByteArray::fromHex(hex);
    state_ = std::make_unique<State>();
    std::ranges::copy(bytesOf(key), state_->publicKey.begin());
    state_->current = *current;
  }

  timer_.setInterval(std::chrono::hours{24});
  connect(&timer_, &QTimer::timeout, this, &UpdateChecker::checkNow);
}

// ---------------------------------------------------------------------------------------------------------------------

UpdateChecker::~UpdateChecker() = default;

// ---------------------------------------------------------------------------------------------------------------------

auto UpdateChecker::networkFetch(QNetworkAccessManager& network) -> Fetch
{
  return [&network](const QUrl& url, qint64 maxBytes, Reply reply) -> void
  {
    if (!isUpdateUrl(url) || maxBytes < 0)
    {
      reply(std::nullopt);
      return;
    }

    auto* response = get(network, url);
    if (maxBytes < std::numeric_limits<qint64>::max())
    {
      response->setReadBufferSize(maxBytes + 1);
    }
    connect(response, &QNetworkReply::readyRead, response,
            [response, maxBytes]() -> void
            {
              if (response->bytesAvailable() > maxBytes)
              {
                response->abort();
              }
            });
    connect(response, &QNetworkReply::finished, response,
            [response, url, maxBytes, reply = std::move(reply)]() -> void
            {
              response->deleteLater();
              if (!succeeded(*response, url) || response->bytesAvailable() > maxBytes)
              {
                reply(std::nullopt);
                return;
              }
              reply(response->readAll());
            });
  };
}

// ---------------------------------------------------------------------------------------------------------------------

auto UpdateChecker::networkDownload(QNetworkAccessManager& network) -> Download
{
  return [&network](const QUrl& url, qint64 size, const QString& path, Progress progress, Done done) -> void
  {
    auto file = std::make_shared<QSaveFile>(path);
    if (!isUpdateUrl(url) || size <= 0 || !file->open(QIODevice::WriteOnly))
    {
      removeInstaller(path);
      done(false);
      return;
    }

    auto* response = get(network, url);
    response->setReadBufferSize(64 * 1024);
    auto written = std::make_shared<qint64>(0);
    const auto drain = [response, file, size, written, progress = std::move(progress)]() -> bool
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
    };
    connect(response, &QNetworkReply::readyRead, response,
            [response, drain]() -> void
            {
              if (!drain())
              {
                response->abort();
              }
            });
    connect(response, &QNetworkReply::finished, response,
            [response, url, file, size, path, written, drain, done = std::move(done)]() -> void
            {
              response->deleteLater();
              const bool ok = succeeded(*response, url) && drain() && *written == size && file->commit();
              if (!ok)
              {
                if (file->isOpen())
                {
                  file->cancelWriting();
                  static_cast<void>(file->commit());
                }
                removeInstaller(path);
              }
              done(ok);
            });
  };
}

// ---------------------------------------------------------------------------------------------------------------------

auto UpdateChecker::available() const -> bool
{
  return state_ != nullptr;
}

// ---------------------------------------------------------------------------------------------------------------------

auto UpdateChecker::asked() const -> bool
{
  return settings_.value(QStringLiteral("updates/asked")).toBool();
}

// ---------------------------------------------------------------------------------------------------------------------

auto UpdateChecker::enabled() const -> bool
{
  return settings_.value(QStringLiteral("updates/enabled")).toBool();
}

// ---------------------------------------------------------------------------------------------------------------------

auto UpdateChecker::newVersion() const -> QString
{
  return newVersion_;
}

// ---------------------------------------------------------------------------------------------------------------------

auto UpdateChecker::notesUrl() const -> QString
{
  return notesUrl_.toString();
}

// ---------------------------------------------------------------------------------------------------------------------

auto UpdateChecker::canInstall() const -> bool
{
#ifdef Q_OS_WIN
  return true;
#else
  return false;
#endif
}

// ---------------------------------------------------------------------------------------------------------------------

auto UpdateChecker::busy() const -> bool
{
  return busy_;
}

// ---------------------------------------------------------------------------------------------------------------------

auto UpdateChecker::progress() const -> qreal
{
  return progress_;
}

// ---------------------------------------------------------------------------------------------------------------------

auto UpdateChecker::error() const -> QString
{
  return error_;
}

// ---------------------------------------------------------------------------------------------------------------------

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

// ---------------------------------------------------------------------------------------------------------------------

auto UpdateChecker::checkNow() -> void
{
  if (!available() || !enabled())
  {
    return;
  }

  const QPointer<UpdateChecker> self{this};
  const QUrl manifestUrl{QStringLiteral(EPM_UPDATE_BASE_URL) + QStringLiteral("/manifest"), QUrl::StrictMode};
  fetch_(manifestUrl, 4096,
         [self, manifestUrl](std::optional<QByteArray> manifest) -> void
         {
           if (!self || !manifest || !self->enabled())
           {
             return;
           }

           const QUrl signatureUrl{manifestUrl.toString() + QStringLiteral(".sig")};
           self->fetch_(signatureUrl, 64,
                        [self, manifest = std::move(*manifest)](std::optional<QByteArray> signature) -> void
                        {
                          if (self && signature && self->enabled())
                          {
                            self->acceptUpdate(manifest, *signature);
                          }
                        });
         });
}

// ---------------------------------------------------------------------------------------------------------------------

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
  const auto result = epm::update::check(bytesOf(manifest), bytesOf(signature), state_->publicKey, state_->current,
                                         platform, EPM_UPDATE_ALLOW_LOOPBACK);
  if (!result || !*result)
  {
    return;
  }

  const auto& update = **result;
  const auto& version = update.version;
  const QString text = QStringLiteral("%1.%2.%3").arg(version.major).arg(version.minor).arg(version.patch);
  if (text == settings_.value(QStringLiteral("updates/skipped")).toString())
  {
    return;
  }

  const QUrl download{QString::fromStdString(update.url), QUrl::StrictMode};
  const QUrl notes{QString::fromStdString(update.notes), QUrl::StrictMode};
  if (!isUpdateUrl(download) || (!update.notes.empty() && !isUpdateUrl(notes)))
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

// ---------------------------------------------------------------------------------------------------------------------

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

// ---------------------------------------------------------------------------------------------------------------------

auto UpdateChecker::openDownload() const -> void
{
  if (!downloadUrl_.isEmpty())
  {
    QDesktopServices::openUrl(downloadUrl_);
  }
}

// ---------------------------------------------------------------------------------------------------------------------

auto UpdateChecker::openNotes() const -> void
{
  if (!notesUrl_.isEmpty())
  {
    QDesktopServices::openUrl(notesUrl_);
  }
}

// ---------------------------------------------------------------------------------------------------------------------

auto UpdateChecker::start() -> void
{
  if (canInstall() && safeDirectory(updatesPath_))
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

// ---------------------------------------------------------------------------------------------------------------------

auto UpdateChecker::installUpdate() -> void
{
  if (!canInstall() || busy_ || downloadUrl_.isEmpty() || !enabled())
  {
    return;
  }

  error_.clear();
  progress_ = 0;
  if (!download_ || updatesPath_.isEmpty() || !QDir{}.mkpath(updatesPath_) || !safeDirectory(updatesPath_))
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
  const QString path = target->path;

  busy_ = true;
  const QPointer<UpdateChecker> self{this};
  emit installChanged();
  if (!self)
  {
    return;
  }
  download_(
      downloadUrl_, size_, path,
      [self](qreal value) -> void
      {
        if (self && self->busy_)
        {
          self->progress_ = std::clamp(value, qreal{0}, qreal{1});
          emit self->installChanged();
        }
      },
      [self, target = std::move(target), path, size = size_, sha256 = sha256_](bool downloaded) mutable -> void
      {
        auto file = std::move(target);
        if (!self || !file)
        {
          return;
        }
        if (!downloaded || !matchesInstaller(path, size, sha256))
        {
          file.reset();
          self->installFailed(downloaded ? tr("The update installer did not match the signed manifest.")
                                         : tr("Could not download the update installer."));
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
      });
}

// ---------------------------------------------------------------------------------------------------------------------

auto UpdateChecker::installFailed(QString message) -> void
{
  error_ = std::move(message);
  busy_ = false;
  emit installChanged();
}

// ---------------------------------------------------------------------------------------------------------------------
