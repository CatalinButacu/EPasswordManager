#include <epm/app/auto_type.hpp>
#include <epm/app/session.hpp>

#include <QCoreApplication>
#include <QEvent>
#include <QGuiApplication>
#include <QObject>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QStandardPaths>
#include <QString>
#include <QVariant>
#include <QWindow>

// ---------------------------------------------------------------------------------------------------------------------

namespace
{
  class ActivityFilter : public QObject
  {
  public:
    explicit ActivityFilter(epm::app::Session& session) : session_{session}
    {
    }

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
    epm::app::Session& session_;
  };
}

// ---------------------------------------------------------------------------------------------------------------------

auto main(int argc, char* argv[]) -> int
{
  QGuiApplication application{argc, argv};
  QGuiApplication::setApplicationName(QStringLiteral("EPasswordManager"));
  QGuiApplication::setOrganizationName(QStringLiteral("EPasswordManager"));
  QQuickStyle::setStyle(QStringLiteral("Material"));

  QString vaultPath = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
  vaultPath += QStringLiteral("/vault.epmv");
  epm::app::Session session{vaultPath};

  ActivityFilter activity{session};
  application.installEventFilter(&activity);
  QObject::connect(&application, &QGuiApplication::applicationStateChanged, &session,
                   [&session](Qt::ApplicationState state) -> void
                   {
                     if (state == Qt::ApplicationSuspended)
                     {
                       session.lock();
                     }
                   });

  epm::app::AutoType autoType{session};

  QQmlApplicationEngine engine;
  engine.setInitialProperties({{QStringLiteral("session"), QVariant::fromValue(&session)},
                               {QStringLiteral("autoType"), QVariant::fromValue(&autoType)}});
  QObject::connect(
      &engine, &QQmlApplicationEngine::objectCreationFailed, &application, []() -> void { QCoreApplication::exit(1); },
      Qt::QueuedConnection);
  engine.loadFromModule("Epm", "Main");
  const auto roots = engine.rootObjects();
  if (!roots.isEmpty())
  {
    autoType.setWindow(qobject_cast<QWindow*>(roots.first()));
  }
  return QGuiApplication::exec();
}

// ---------------------------------------------------------------------------------------------------------------------
