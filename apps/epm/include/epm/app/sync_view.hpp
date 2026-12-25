#ifndef EPM_APP_SYNC_VIEW_HPP
#define EPM_APP_SYNC_VIEW_HPP

#include <epm/app/sync_client.hpp>

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>

namespace epm::app
{
  class Session;

  class SyncView : public QObject
  {
    Q_OBJECT
    Q_PROPERTY(bool available READ available CONSTANT);
    Q_PROPERTY(bool configured READ configured NOTIFY changed);
    Q_PROPERTY(bool busy READ busy NOTIFY changed);
    Q_PROPERTY(bool mfaRequired READ mfaRequired NOTIFY changed);
    Q_PROPERTY(bool mfaPending READ mfaPending NOTIFY changed);
    Q_PROPERTY(bool mfaReplacing READ mfaReplacing NOTIFY changed);
    Q_PROPERTY(bool hasRemoteVault READ hasRemoteVault NOTIFY changed);
    Q_PROPERTY(bool synced READ synced NOTIFY changed);
    Q_PROPERTY(bool pendingJoin READ pendingJoin NOTIFY changed);
    Q_PROPERTY(bool joinReady READ joinReady NOTIFY changed);
    Q_PROPERTY(QString error READ error NOTIFY changed);
    Q_PROPERTY(QString mfaSecret READ mfaSecret NOTIFY changed);
    Q_PROPERTY(QString otpauthUri READ otpauthUri NOTIFY changed);
    Q_PROPERTY(QStringList qrModules READ qrModules NOTIFY changed);
    Q_PROPERTY(QString recoveryCode READ recoveryCode NOTIFY changed);
    Q_PROPERTY(QString pairingCodeText READ pairingCodeText NOTIFY changed);
    Q_PROPERTY(qint64 pairingExpires READ pairingExpires NOTIFY changed);
    Q_PROPERTY(QVariantList devices READ devices NOTIFY changed);

  public:
    SyncView(SyncClient& client, Session& session);

    [[nodiscard]] auto available() const -> bool;
    [[nodiscard]] auto configured() const -> bool;
    [[nodiscard]] auto busy() const -> bool;
    [[nodiscard]] auto mfaRequired() const -> bool;
    [[nodiscard]] auto mfaPending() const -> bool;
    [[nodiscard]] auto mfaReplacing() const -> bool;
    [[nodiscard]] auto hasRemoteVault() const -> bool;
    [[nodiscard]] auto synced() const -> bool;
    [[nodiscard]] auto pendingJoin() const -> bool;
    [[nodiscard]] auto joinReady() const -> bool;
    [[nodiscard]] auto error() const -> QString;
    [[nodiscard]] auto mfaSecret() const -> QString;
    [[nodiscard]] auto otpauthUri() const -> QString;
    [[nodiscard]] auto qrModules() const -> QStringList;
    [[nodiscard]] auto recoveryCode() const -> QString;
    [[nodiscard]] auto pairingCodeText() const -> QString;
    [[nodiscard]] auto pairingExpires() const -> qint64;
    [[nodiscard]] auto devices() const -> QVariantList;

    Q_INVOKABLE void createAccount(const QString& invite);
    Q_INVOKABLE void beginMfa();
    Q_INVOKABLE void replaceMfa(const QString& code, bool isRecovery);
    Q_INVOKABLE void confirmMfa(const QString& code);
    Q_INVOKABLE void pairingCode();
    Q_INVOKABLE void join(const QString& pairingCode, const QString& code, bool isRecovery);
    Q_INVOKABLE void retryDownload();
    Q_INVOKABLE bool unlockJoined(const QString& password);
    Q_INVOKABLE void syncNow();
    Q_INVOKABLE void refreshDevices();
    Q_INVOKABLE void removeDevice(const QString& id);
    Q_INVOKABLE bool turnOff();
    Q_INVOKABLE void deleteAccount();
    Q_INVOKABLE void copyText(const QString& text);
    Q_INVOKABLE void clearSecrets();

  signals:
    void changed();

  private:
    enum class Action
    {
      Other,
      Create,
      Begin,
      ReplaceTotp,
      ReplaceRecovery,
      Confirm,
      Pair,
      JoinTotp,
      JoinRecovery,
      Sync,
      Devices,
      Remove,
      Delete
    };

    auto completion(Action action) -> SyncClient::Done;
    auto complete(Action action, quint64 generation, const SyncClient::Result& result) -> void;
    auto clearSetup() -> void;
    auto onClientChanged() -> void;
    auto onSessionChanged() -> void;
    auto trackSetup(Action action, const SyncClient::Result& result) -> void;
    auto finish(Action action, const SyncClient::Result& result) -> void;
    auto showResult(Action action, const QJsonValue& data) -> void;
    [[nodiscard]] static auto actionError(Action action, const SyncClient::Result& result)
        -> QString;
    auto showSetup(const QJsonValue& data) -> void;
    auto showPairing(const QJsonValue& data) -> void;
    auto showDevices(const QJsonValue& data) -> void;

    SyncClient& client_;
    Session& session_;
    quint64 generation_ = 0;
    Action pendingSetup_ = Action::Other;
    bool recoveryJoin_ = false;
    QString error_;
    QString mfaSecret_;
    QString otpauthUri_;
    QStringList qrModules_;
    QString recoveryCode_;
    QString pairingCodeText_;
    qint64 pairingExpires_ = 0;
    QVariantList devices_;
  };
}

#endif
