#ifndef EPM_APP_UPDATE_CHECKER_HPP
#define EPM_APP_UPDATE_CHECKER_HPP

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <functional>
#include <memory>
#include <optional>

class QNetworkAccessManager;
class QSettings;

namespace epm::app
{
  class UpdateChecker : public QObject
  {
    Q_OBJECT
    Q_PROPERTY(bool available READ available CONSTANT);
    Q_PROPERTY(bool asked READ asked NOTIFY settingsChanged);
    Q_PROPERTY(bool enabled READ enabled NOTIFY settingsChanged);
    Q_PROPERTY(QString newVersion READ newVersion NOTIFY updateChanged);
    Q_PROPERTY(QString notesUrl READ notesUrl NOTIFY updateChanged);
    Q_PROPERTY(bool canInstall READ canInstall CONSTANT);
    Q_PROPERTY(bool busy READ busy NOTIFY installChanged);
    Q_PROPERTY(qreal progress READ progress NOTIFY installChanged);
    Q_PROPERTY(QString error READ error NOTIFY installChanged);

  public:
    using Reply = std::function<void(std::optional<QByteArray>)>;
    using Fetch = std::function<void(const QUrl& url, qint64 maxBytes, Reply reply)>;
    using Progress = std::function<void(qreal)>;
    using Done = std::function<void(bool)>;
    using Download = std::function<void(const QUrl&, qint64, const QString&, Progress, Done)>;
    using Launcher = std::function<bool(const QString& path, const QStringList& arguments)>;
    enum class InstallResult { success, cancelled, failed };
    using InstallDone = std::function<void(InstallResult)>;
    struct AsyncInstaller
    {
      std::function<bool()> checkPermission;
      std::function<void(const QString&, InstallDone)> install;
    };

    UpdateChecker(QSettings& settings, QString publicKeyHex, QString currentVersion, Fetch fetch,
                  Download download = {}, Launcher launcher = {}, QString dataLocation = {},
                  AsyncInstaller asyncInstaller = {});
    ~UpdateChecker() override;
    UpdateChecker(const UpdateChecker&) = delete;
    UpdateChecker(UpdateChecker&&) = delete;
    auto operator=(const UpdateChecker&) -> UpdateChecker& = delete;
    auto operator=(UpdateChecker&&) -> UpdateChecker& = delete;

    [[nodiscard]] static auto networkFetch(QNetworkAccessManager& network) -> Fetch;
    [[nodiscard]] static auto networkDownload(QNetworkAccessManager& network) -> Download;

    [[nodiscard]] auto available() const -> bool;
    [[nodiscard]] auto asked() const -> bool;
    [[nodiscard]] auto enabled() const -> bool;
    [[nodiscard]] auto newVersion() const -> QString;
    [[nodiscard]] auto notesUrl() const -> QString;
    [[nodiscard]] auto canInstall() const -> bool;
    [[nodiscard]] auto busy() const -> bool;
    [[nodiscard]] auto progress() const -> qreal;
    [[nodiscard]] auto error() const -> QString;

    Q_INVOKABLE void setEnabled(bool on);
    Q_INVOKABLE void checkNow();
    Q_INVOKABLE void skip();
    Q_INVOKABLE void openDownload() const;
    Q_INVOKABLE void openNotes() const;
    Q_INVOKABLE void installUpdate();

    auto start() -> void;

  signals:
    void settingsChanged();
    void updateChanged();
    void installChanged();
    void aboutToInstall();
    void quitRequested();

  private:
    struct State;

    auto acceptUpdate(const QByteArray& manifest, const QByteArray& signature) -> void;
    auto checkInstallPermission() -> bool;
    auto finishAsyncInstall(InstallResult result) -> void;
    auto installFailed(QString message) -> void;

    QSettings& settings_;
    Fetch fetch_;
    Download download_;
    Launcher launcher_;
    AsyncInstaller asyncInstaller_;
    std::unique_ptr<State> state_;
    QTimer timer_;
    QString newVersion_;
    QUrl downloadUrl_;
    QUrl notesUrl_;
    QString updatesPath_;
    QByteArray sha256_;
    qint64 size_ = 0;
    bool busy_ = false;
    qreal progress_ = 0;
    QString error_;
  };
}

#endif
