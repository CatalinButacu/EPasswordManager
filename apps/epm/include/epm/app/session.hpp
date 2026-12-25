#ifndef EPM_APP_SESSION_HPP
#define EPM_APP_SESSION_HPP

#include <epm/app/entry_model.hpp>

#include <QByteArray>
#include <QByteArrayView>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <utility>

namespace epm::app
{
  class Session : public QObject
  {
    Q_OBJECT
    Q_PROPERTY(bool unlocked READ unlocked NOTIFY unlockedChanged);
    Q_PROPERTY(bool vaultExists READ vaultExists NOTIFY vaultExistsChanged);
    Q_PROPERTY(bool backupExists READ backupExists NOTIFY vaultExistsChanged);
    Q_PROPERTY(QString error READ error NOTIFY errorChanged);
    Q_PROPERTY(epm::app::EntryModel* entries READ entries CONSTANT);

  public:
    explicit Session(QString vaultPath);
    explicit Session(QString vaultPath, std::uint32_t kdfPasses,
                     std::uint32_t kdfMemoryKib, int autoLockMs = 5 * 60 * 1000,
                     QObject* parent = nullptr, int clipboardClearMs = 30 * 1000);
    ~Session() override;
    Session(const Session&) = delete;
    Session(Session&&) = delete;
    auto operator=(const Session&) -> Session& = delete;
    auto operator=(Session&&) -> Session& = delete;

    [[nodiscard]] auto unlocked() const -> bool;
    [[nodiscard]] auto vaultExists() const -> bool;
    [[nodiscard]] auto backupExists() const -> bool;
    [[nodiscard]] auto error() const -> QString;
    [[nodiscard]] auto entries() const -> EntryModel*;

    Q_INVOKABLE bool create(const QString& password, const QString& confirm);
    Q_INVOKABLE QString masterHint(const QString& password) const;
    Q_INVOKABLE QString suggestPassphrase() const;
    Q_INVOKABLE bool open(const QString& password);
    Q_INVOKABLE QVariantMap backupInfo(const QString& password);
    Q_INVOKABLE bool restoreBackup(const QString& password);
    Q_INVOKABLE void lock();
    Q_INVOKABLE QVariantMap entry(const QString& id) const;
    Q_INVOKABLE bool saveEntry(const QString& id, const QString& title, const QString& username,
                               const QString& url, const QString& password, const QString& notes);
    Q_INVOKABLE bool removeEntry(const QString& id);
    Q_INVOKABLE QString generatePassword() const;
    Q_INVOKABLE void setFilter(const QString& text);
    Q_INVOKABLE QVariantList report() const;
    Q_INVOKABLE void copySecret(const QString& text);
    Q_INVOKABLE bool copyPassword(const QString& id);
    Q_INVOKABLE void touch();
    Q_INVOKABLE QVariantList candidates(const QString& windowTitle, const QString& search) const;

    [[nodiscard]] auto credentials(int vaultIndex) const
        -> std::optional<std::pair<QString, QString>>;

  signals:
    void unlockedChanged();
    void vaultExistsChanged();
    void errorChanged();
    void vaultSaved();

  private:
    friend class SyncClient;
    struct State;
    struct SyncSnapshot
    {
      QByteArray fingerprint;
      QByteArray blob;
      bool matchesRemote = false;
    };

    auto setError(const QString& text) -> void;
    auto afterUnlock() -> void;
    auto refresh() -> void;
    [[nodiscard]] auto syncFingerprint() const -> QByteArray;
    auto syncSnapshot(QByteArrayView remote, bool forceUpload)
        -> std::expected<SyncSnapshot, QString>;
    auto protectSyncState(QByteArrayView bytes, bool decrypt) const
        -> std::expected<QByteArray, QString>;
    auto installJoinedVault(QByteArrayView blob, const QString& password)
        -> std::optional<QByteArray>;
    auto rollbackJoinedVault() -> bool;

    QString vaultPath_;
    std::uint32_t kdfPasses_;
    std::uint32_t kdfMemoryKib_;
    QString filter_;
    QString error_;
    std::unique_ptr<State> state_;
    EntryModel* entries_;
    QTimer idleTimer_;
#ifndef Q_OS_ANDROID
    QByteArray copiedHash_;
    QTimer clipboardTimer_;
#endif
  };
}

#endif
