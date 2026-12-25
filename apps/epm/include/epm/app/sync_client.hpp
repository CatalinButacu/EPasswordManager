#ifndef EPM_APP_SYNC_CLIENT_HPP
#define EPM_APP_SYNC_CLIENT_HPP

#include <QByteArray>
#include <QJsonValue>
#include <QMap>
#include <QObject>
#include <QString>
#include <QUrl>
#include <functional>
#include <memory>

class QNetworkAccessManager;

namespace epm::app
{
  class Session;

  class SyncClient : public QObject
  {
    Q_OBJECT
    Q_PROPERTY(bool available READ available CONSTANT);
    Q_PROPERTY(bool configured READ configured NOTIFY changed);
    Q_PROPERTY(bool busy READ busy NOTIFY changed);
    Q_PROPERTY(bool mfaRequired READ mfaRequired NOTIFY changed);
    Q_PROPERTY(QString deviceId READ deviceId NOTIFY changed);
    Q_PROPERTY(bool synced READ synced NOTIFY changed);
    Q_PROPERTY(bool pendingJoin READ pendingJoin NOTIFY changed);
    Q_PROPERTY(bool joinReady READ joinReady NOTIFY changed);
    Q_PROPERTY(QString error READ error NOTIFY changed);

  public:
    using Headers = QMap<QByteArray, QByteArray>;

    struct Request
    {
      QByteArray method;
      QByteArray path;
      Headers headers;
      QByteArray body;
    };

    struct Response
    {
      int status = 0;
      Headers headers;
      QByteArray body;
    };

    struct Result
    {
      int status = 0;
      QString error;
      QJsonValue data;
    };

    enum class Factor
    {
      Totp,
      Recovery
    };
    using Reply = std::function<void(Response)>;
    using Transport = std::function<void(const QUrl&, Request, Reply)>;
    using Done = std::function<void(Result)>;
    using Clock = std::function<qint64()>;

    SyncClient(Session& session, Transport transport, QUrl baseUrl = configuredUrl(),
               Clock clock = {}, int uploadDelayMs = 30'000);
    ~SyncClient() override;
    SyncClient(const SyncClient&) = delete;
    SyncClient(SyncClient&&) = delete;
    auto operator=(const SyncClient&) -> SyncClient& = delete;
    auto operator=(SyncClient&&) -> SyncClient& = delete;

    [[nodiscard]] static auto configuredUrl() -> QUrl;
    [[nodiscard]] static auto networkTransport(QNetworkAccessManager& network) -> Transport;

    [[nodiscard]] auto available() const -> bool;
    [[nodiscard]] auto configured() const -> bool;
    [[nodiscard]] auto busy() const -> bool;
    [[nodiscard]] auto mfaRequired() const -> bool;
    [[nodiscard]] auto deviceId() const -> QString;
    [[nodiscard]] auto hasRemoteVault() const -> bool;
    [[nodiscard]] auto synced() const -> bool;
    [[nodiscard]] auto pendingJoin() const -> bool;
    [[nodiscard]] auto joinReady() const -> bool;
    [[nodiscard]] auto error() const -> QString;

    auto createAccount(const QString& invite, Done done = {}) -> void;
    auto beginMfa(Done done = {}) -> void;
    auto beginMfa(Factor factor, const QString& code, Done done = {}) -> void;
    auto confirmMfa(const QString& totp, Done done = {}) -> void;
    auto pairingCode(Done done = {}) -> void;
    auto join(const QString& pairing, Factor factor, const QString& code, Done done = {}) -> void;
    auto resumeJoin(Done done = {}) -> void;
    auto unlockJoinedVault(const QString& password) -> bool;
    auto syncNow(Done done = {}) -> void;
    auto listDevices(Done done = {}) -> void;
    auto removeDevice(const QString& id, Done done = {}) -> void;
    auto deleteAccount(Done done = {}) -> void;
    auto turnOff() -> bool;
    auto applicationActivated() -> void;
    auto applicationDeactivated() -> void;

  signals:
    void changed();

  private:
    auto completePairingSync(Result result, Done done) -> void;

    struct State;
    std::unique_ptr<State> state_;
  };
}

#endif
