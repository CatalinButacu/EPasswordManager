#include <epm/app/session.hpp>

#include <QCoreApplication>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QStandardPaths>
#include <QString>
#include <QVariant>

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

  QQmlApplicationEngine engine;
  engine.setInitialProperties({{QStringLiteral("session"), QVariant::fromValue(&session)}});
  QObject::connect(
      &engine, &QQmlApplicationEngine::objectCreationFailed, &application, []() -> void { QCoreApplication::exit(1); },
      Qt::QueuedConnection);
  engine.loadFromModule("Epm", "Main");
  return QGuiApplication::exec();
}

// ---------------------------------------------------------------------------------------------------------------------
