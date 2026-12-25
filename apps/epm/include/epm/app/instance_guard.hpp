// Desktop vault-folder lock and activation channel.
#ifndef EPM_APP_INSTANCE_GUARD_HPP
#define EPM_APP_INSTANCE_GUARD_HPP

#include <QLocalServer>
#include <QLockFile>
#include <QObject>
#include <QString>

namespace epm::app
{
  class InstanceGuard : public QObject
  {
    Q_OBJECT

  public:
    explicit InstanceGuard(const QString& directory);

    auto tryLock() -> QLockFile::LockError;
    auto listen() -> bool;
    auto requestShow() const -> bool;

  signals:
    void showRequested();

  private:
    auto acceptRequests() -> void;

    QLockFile lock_;
    QLocalServer server_;
    QString serverName_;
  };
}

#endif
