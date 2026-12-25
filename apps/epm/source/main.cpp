#include <epm/app/auto_type.hpp>
#include <epm/app/session.hpp>
#include <epm/app/sync_client.hpp>
#include <epm/app/sync_view.hpp>
#include <epm/app/update_checker.hpp>

#include <QCoreApplication>
#include <QDir>
#include <QEvent>
#include <QGuiApplication>
#include <QNetworkAccessManager>
#include <QObject>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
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

  auto lockOnSuspend(Session& session, Qt::ApplicationState state) -> void
  {
    if (state == Qt::ApplicationSuspended)
    {
      session.lock();
    }
  }

  // -----------------------------------------------------------------------------------------------

  auto syncOnActivation(SyncClient& sync, Qt::ApplicationState state) -> void
  {
    if (state == Qt::ApplicationActive)
    {
      sync.applicationActivated();
    }
  }

  // -----------------------------------------------------------------------------------------------

  auto loadUi(QQmlApplicationEngine& engine, QGuiApplication& application, Session& session,
              AutoType& autoType, UpdateChecker& updates, SyncView& syncView) -> void
  {
    engine.setInitialProperties({{QStringLiteral("session"), QVariant::fromValue(&session)},
                                 {QStringLiteral("autoType"), QVariant::fromValue(&autoType)},
                                 {QStringLiteral("updates"), QVariant::fromValue(&updates)},
                                 {QStringLiteral("syncView"), QVariant::fromValue(&syncView)}});
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &application,
                     []() -> void { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.loadFromModule("Epm", "Main");

    const auto roots = engine.rootObjects();
    if (!roots.isEmpty())
    {
      autoType.setWindow(qobject_cast<QWindow*>(roots.first()));
      updates.start();
    }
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

  auto runApp(QGuiApplication& application, const QString& profileDirectory) -> int
  {
    const bool useDefault = profileDirectory.isEmpty();
    const auto directory = useDefault
        ? QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
        : profileDirectory;
    Session session{QDir{directory}.filePath(QStringLiteral("vault.epmv"))};

    ActivityFilter activity{session};
    application.installEventFilter(&activity);
    QObject::connect(&application, &QGuiApplication::applicationStateChanged, &session,
                     [&session](Qt::ApplicationState state) -> void
                     { lockOnSuspend(session, state); });

    AutoType autoType{session};
    auto settings = makeSettings(profileDirectory);
    QNetworkAccessManager network;
    SyncClient sync{session, SyncClient::networkTransport(network)};
    SyncView syncView{sync, session};
    QObject::connect(&application, &QGuiApplication::applicationStateChanged, &sync,
                     [&sync](Qt::ApplicationState state) -> void
                     { syncOnActivation(sync, state); });

    UpdateChecker updates{settings, QStringLiteral(EPM_UPDATE_PUBLIC_KEY),
                          QStringLiteral(EPM_APP_VERSION), UpdateChecker::networkFetch(network),
                          UpdateChecker::networkDownload(network)};
    QObject::connect(&updates, &UpdateChecker::aboutToInstall, &session, &Session::lock);
    QObject::connect(&updates, &UpdateChecker::quitRequested, &application,
                     &QCoreApplication::quit);

    QQmlApplicationEngine engine;
    loadUi(engine, application, session, autoType, updates, syncView);
    return QGuiApplication::exec();
  }
}

// -------------------------------------------------------------------------------------------------

auto main(int argc, char* argv[]) -> int
{
  QGuiApplication application{argc, argv};
  QGuiApplication::setApplicationName(QStringLiteral(EPM_APP_NAME));
  QGuiApplication::setOrganizationName(QStringLiteral(EPM_APP_NAME));
  QQuickStyle::setStyle(QStringLiteral("Basic"));

  const auto profileDirectory = dataDirectoryOverride();
  if (!profileDirectory.isEmpty())
  {
    if (!QDir{}.mkpath(profileDirectory))
    {
      qCritical("Could not create the EPM_DATA_DIR profile directory.");
      return 1;
    }
  }
  return runApp(application, profileDirectory);
}
