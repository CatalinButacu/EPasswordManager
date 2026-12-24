#ifndef EPM_APP_UPDATE_CHECKER_HPP
#define EPM_APP_UPDATE_CHECKER_HPP

#include <QByteArray>
#include <QObject>
#include <QString>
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
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(bool asked READ asked NOTIFY settingsChanged)
    Q_PROPERTY(bool enabled READ enabled NOTIFY settingsChanged)
    Q_PROPERTY(QString newVersion READ newVersion NOTIFY updateChanged)
    Q_PROPERTY(QString notesUrl READ notesUrl NOTIFY updateChanged)

  public:
    using Reply = std::function<void(std::optional<QByteArray>)>;
    using Fetch = std::function<void(const QUrl& url, qint64 maxBytes, Reply reply)>;

    UpdateChecker(QSettings& settings, QString publicKeyHex, QString currentVersion, Fetch fetch,
                  QObject* parent = nullptr);
    ~UpdateChecker() override;

    [[nodiscard]] static auto networkFetch(QNetworkAccessManager& network) -> Fetch;

    [[nodiscard]] auto available() const -> bool;
    [[nodiscard]] auto asked() const -> bool;
    [[nodiscard]] auto enabled() const -> bool;
    [[nodiscard]] auto newVersion() const -> QString;
    [[nodiscard]] auto notesUrl() const -> QString;

    Q_INVOKABLE void setEnabled(bool on);
    Q_INVOKABLE void checkNow();
    Q_INVOKABLE void skip();
    Q_INVOKABLE void openDownload() const;
    Q_INVOKABLE void openNotes() const;

    auto start() -> void;

  signals:
    void settingsChanged();
    void updateChanged();

  private:
    struct State;

    auto acceptUpdate(const QByteArray& manifest, const QByteArray& signature) -> void;

    QSettings& settings_;
    Fetch fetch_;
    std::unique_ptr<State> state_;
    QTimer timer_;
    QString newVersion_;
    QUrl downloadUrl_;
    QUrl notesUrl_;
  };
}

#endif
