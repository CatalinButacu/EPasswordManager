// Desktop vault-folder lock and activation channel.
#include <epm/app/instance_guard.hpp>

#include <QCryptographicHash>
#include <QDir>
#include <QLocalSocket>

#ifdef Q_OS_WIN
#include <windows.h>
#elif defined(Q_OS_MACOS)
#include <unistd.h>
#endif

using epm::app::InstanceGuard;

namespace
{
  constexpr int activationTimeoutMs = 1500;
  constexpr char acknowledged = '1';

  auto serverName(const QString& directory) -> QString
  {
    const auto path = QDir{directory}.canonicalPath();
    const auto hash = QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Sha256);
    const auto prefix = hash.first(16);
    return QStringLiteral("epm-") + QString::fromLatin1(prefix.toHex());
  }

#ifdef Q_OS_MACOS
  // -----------------------------------------------------------------------------------------------

  auto sameUser(const QLocalSocket& socket) -> bool
  {
    uid_t uid = 0;
    gid_t gid = 0;
    const auto descriptor = static_cast<int>(socket.socketDescriptor());
    const auto result = getpeereid(descriptor, &uid, &gid);
    return result == 0 && uid == geteuid();
  }
#endif
}

// -------------------------------------------------------------------------------------------------

InstanceGuard::InstanceGuard(const QString& directory)
    : lock_{QDir{directory}.filePath(QStringLiteral("vault.epmv.lock"))},
      serverName_{serverName(directory)}
{
  lock_.setStaleLockTime(0);
  server_.setSocketOptions(QLocalServer::UserAccessOption);
  connect(&server_, &QLocalServer::newConnection, this, &InstanceGuard::acceptRequests);
}

// -------------------------------------------------------------------------------------------------

auto InstanceGuard::tryLock() -> QLockFile::LockError
{
  if (lock_.tryLock())
  {
    return QLockFile::NoError;
  }
  return lock_.error();
}

// -------------------------------------------------------------------------------------------------

auto InstanceGuard::listen() -> bool
{
  if (server_.listen(serverName_))
  {
    return true;
  }

#ifndef Q_OS_WIN
  if (server_.serverError() == QAbstractSocket::AddressInUseError)
  {
    if (QLocalServer::removeServer(serverName_))
    {
      return server_.listen(serverName_);
    }
  }
#endif

  return false;
}

// -------------------------------------------------------------------------------------------------

auto InstanceGuard::requestShow() const -> bool
{
#ifdef Q_OS_WIN
  qint64 pid = 0;
  if (lock_.getLockInfo(&pid, nullptr, nullptr))
  {
    if (AllowSetForegroundWindow(static_cast<DWORD>(pid)) == FALSE)
    {
      qWarning("Could not grant foreground access to the running instance.");
    }
  }
#endif

  QLocalSocket socket;
  socket.connectToServer(serverName_, QIODevice::ReadOnly);
  if (!socket.waitForConnected(activationTimeoutMs))
  {
    return false;
  }

#ifdef Q_OS_MACOS
  if (!sameUser(socket))
  {
    return false;
  }
#endif

  if (socket.bytesAvailable() == 0)
  {
    if (!socket.waitForReadyRead(activationTimeoutMs))
    {
      return false;
    }
  }
  char reply = 0;
  return socket.getChar(&reply) && reply == acknowledged;
}

// -------------------------------------------------------------------------------------------------

auto InstanceGuard::acceptRequests() -> void
{
  while (auto* socket = server_.nextPendingConnection())
  {
    connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
    if (socket->state() == QLocalSocket::UnconnectedState)
    {
      socket->deleteLater();
      continue;
    }

#ifdef Q_OS_MACOS
    if (!sameUser(*socket))
    {
      socket->disconnectFromServer();
      continue;
    }
#endif

    emit showRequested();
    socket->putChar(acknowledged);
    socket->disconnectFromServer();
  }
}
