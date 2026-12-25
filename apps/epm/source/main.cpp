#include <epm/app/auto_type.hpp>
#include <epm/app/session.hpp>
#include <epm/app/sync_client.hpp>
#include <epm/app/sync_view.hpp>
#include <epm/app/update_checker.hpp>

#include <functional>

#include <QCoreApplication>

#if !defined(Q_OS_ANDROID) && !defined(Q_OS_IOS)
#include <epm/app/instance_guard.hpp>

#include <QApplication>
#include <QMessageBox>
#endif

#include <QDir>
#include <QEvent>
#include <QGuiApplication>
#include <QNetworkAccessManager>
#include <QObject>
#include <QQmlApplicationEngine>
#include <QSettings>
#include <QStandardPaths>
#include <QString>
#include <QVariant>
#include <QWindow>

namespace
{
  using epm::app::AutoType;
  using epm::app::Session;
  using epm::app::SyncClient;
  using epm::app::SyncView;
  using epm::app::UpdateChecker;
  using WindowReady = std::function<void(QWindow&)>;

#if !defined(Q_OS_ANDROID) && !defined(Q_OS_IOS)
  using epm::app::InstanceGuard;

  auto restoreWindow(QWindow& window) -> void
  {
    const auto states = window.windowStates();
    window.setWindowStates(states & ~Qt::WindowMinimized);
    window.setVisible(true);
    window.raise();
    window.requestActivate();
  }

  // -----------------------------------------------------------------------------------------------

  auto startupError(const QString& message) -> int
  {
    qCritical("%s", qPrintable(message));
    QMessageBox::critical(nullptr, QCoreApplication::applicationName(), message);
    return 1;
  }

  // -----------------------------------------------------------------------------------------------

  auto lockFailure(const InstanceGuard& guard, QLockFile::LockError error) -> int
  {
    if (error == QLockFile::LockFailedError)
    {
      if (!guard.requestShow())
      {
        QMessageBox::information(nullptr, QCoreApplication::applicationName(),
                                 QObject::tr("The app is already open for this vault folder."));
      }
      return 0;
    }

    if (error == QLockFile::PermissionError)
    {
      return startupError(QObject::tr("Permission denied while locking the vault folder."));
    }
    return startupError(QObject::tr("Could not lock the vault folder: unknown lock error."));
  }
#endif

  class ActivityFilter : public QObject
  {
  public:
    explicit ActivityFilter(Session& session) : session_{session}
    {
    }

    // ---------------------------------------------------------------------------------------------

    auto eventFilter(QObject* watched, QEvent* event) -> bool override
    {
      switch (event->type())
      {
        case QEvent::KeyPress:
        case QEvent::MouseButtonPress:
        case QEvent::TouchBegin:
        case QEvent::Wheel:
          session_.touch();
          break;

        default:
          break;
      }
      return QObject::eventFilter(watched, event);
    }

  private:
    Session& session_;
  };

  auto onApplicationState(SyncClient& sync, Session& session, Qt::ApplicationState state) -> void
  {
    if (state == Qt::ApplicationActive)
    {
      sync.applicationActivated();
      return;
    }
    sync.applicationDeactivated();
    if (state == Qt::ApplicationSuspended)
    {
      session.lock();
    }
  }

  // -----------------------------------------------------------------------------------------------

  auto loadUi(QQmlApplicationEngine& engine, QGuiApplication& application, Session& session,
              AutoType& autoType, UpdateChecker& updates, SyncView& syncView) -> QWindow*
  {
    engine.setInitialProperties({{QStringLiteral("session"), QVariant::fromValue(&session)},
                                 {QStringLiteral("autoType"), QVariant::fromValue(&autoType)},
                                 {QStringLiteral("updates"), QVariant::fromValue(&updates)},
                                 {QStringLiteral("syncView"), QVariant::fromValue(&syncView)}});
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &application,
                     []() -> void { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.loadFromModule("Epm", "Main");

    const auto roots = engine.rootObjects();
    if (roots.isEmpty())
    {
      return nullptr;
    }
    auto* window = qobject_cast<QWindow*>(roots.first());
    autoType.setWindow(window);
    updates.start();
    return window;
  }

  // -----------------------------------------------------------------------------------------------

  auto dataDirectoryOverride() -> QString
  {
    if constexpr (EPM_TEST_PROFILE)
    {
      return qEnvironmentVariable("EPM_DATA_DIR");
    }
    return {};
  }

  // -----------------------------------------------------------------------------------------------

  auto vaultDirectory(const QString& profileDirectory) -> QString
  {
    if (!profileDirectory.isEmpty())
    {
      return profileDirectory;
    }
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
  }

  // -----------------------------------------------------------------------------------------------

  auto makeSettings(const QString& directory) -> QSettings
  {
    if (directory.isEmpty())
    {
      return QSettings{};
    }
    const auto path = QDir{directory}.filePath(QStringLiteral("settings.ini"));
    return QSettings{path, QSettings::IniFormat};
  }

  // -----------------------------------------------------------------------------------------------

  auto runApp(QGuiApplication& application, const QString& profileDirectory,
              const QString& directory, const WindowReady& windowReady) -> int
  {
    Session session{QDir{directory}.filePath(QStringLiteral("vault.epmv"))};

    ActivityFilter activity{session};
    application.installEventFilter(&activity);

    AutoType autoType{session};
    auto settings = makeSettings(profileDirectory);
    QNetworkAccessManager network;
    SyncClient sync{session, SyncClient::networkTransport(network)};
    SyncView syncView{sync, session};
    QObject::connect(&application, &QGuiApplication::applicationStateChanged, &sync,
                     [&sync, &session](Qt::ApplicationState state) -> void
                     { onApplicationState(sync, session, state); });

    UpdateChecker updates{settings, QStringLiteral(EPM_UPDATE_PUBLIC_KEY),
                          QStringLiteral(EPM_APP_VERSION), UpdateChecker::networkFetch(network),
                          UpdateChecker::networkDownload(network)};
    QObject::connect(&updates, &UpdateChecker::aboutToInstall, &session, &Session::lock);
    QObject::connect(&updates, &UpdateChecker::quitRequested, &application,
                     &QCoreApplication::quit);

    QQmlApplicationEngine engine;
    auto* window = loadUi(engine, application, session, autoType, updates, syncView);
    if (window != nullptr && windowReady)
    {
      windowReady(*window);
    }
    return QGuiApplication::exec();
  }

#if !defined(Q_OS_ANDROID) && !defined(Q_OS_IOS)
  // -----------------------------------------------------------------------------------------------

  auto runDesktop(QGuiApplication& application, const QString& profileDirectory,
                  const QString& directory) -> int
  {
    const bool hasDirectory = !directory.isEmpty();
    if (!hasDirectory || !QDir{}.mkpath(directory))
    {
      return startupError(QObject::tr("Could not create the vault folder."));
    }

    InstanceGuard guard{directory};
    const auto error = guard.tryLock();
    if (error != QLockFile::NoError)
    {
      return lockFailure(guard, error);
    }

    if (!guard.listen())
    {
      return startupError(QObject::tr("Could not start the vault window activation service."));
    }

    const auto showOnRequest = [&guard](QWindow& window) -> void
    {
      QObject::connect(&guard, &InstanceGuard::showRequested, &window,
                       [&window]() -> void { restoreWindow(window); });
    };
    return runApp(application, profileDirectory, directory, showOnRequest);
  }
#endif
}

// -------------------------------------------------------------------------------------------------

auto main(int argc, char* argv[]) -> int
{
#if !defined(Q_OS_ANDROID) && !defined(Q_OS_IOS)
  QApplication application{argc, argv};
#else
  QGuiApplication application{argc, argv};
#endif
  QGuiApplication::setApplicationName(QStringLiteral(EPM_APP_NAME));
  QGuiApplication::setOrganizationName(QStringLiteral(EPM_APP_NAME));

  const auto profileDirectory = dataDirectoryOverride();
  const auto directory = vaultDirectory(profileDirectory);

#if !defined(Q_OS_ANDROID) && !defined(Q_OS_IOS)
  return runDesktop(application, profileDirectory, directory);
#else
  if (!profileDirectory.isEmpty())
  {
    if (!QDir{}.mkpath(profileDirectory))
    {
      qCritical("Could not create the EPM_DATA_DIR profile directory.");
      return 1;
    }
  }

  return runApp(application, profileDirectory, directory, {});
#endif
}
