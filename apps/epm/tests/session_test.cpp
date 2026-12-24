#include <epm/app/session.hpp>

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QString>
#include <QTemporaryDir>
#include <QVariantList>
#include <QVariantMap>

#include <catch2/catch_test_macros.hpp>

using epm::app::Session;

// ---------------------------------------------------------------------------------------------------------------------

namespace
{
  constexpr std::uint32_t fast_passes = 1;
  constexpr std::uint32_t fast_memory_kib = 8;
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("create, add two entries, close, reopen")
{
  QTemporaryDir folder;
  REQUIRE(folder.isValid());
  const QString path = folder.filePath(QStringLiteral("vault.epmv"));

  {
    Session session{path, fast_passes, fast_memory_kib};
    CHECK_FALSE(session.vaultExists());
    REQUIRE(session.create(QStringLiteral("correct-horse-staple-7"), QStringLiteral("correct-horse-staple-7")));
    CHECK(session.unlocked());
    REQUIRE(session.saveEntry(-1, QStringLiteral("Bank"), QStringLiteral("me"), {}, QStringLiteral("pw1"), {}));
    REQUIRE(session.saveEntry(-1, QStringLiteral("Mail"), {}, {}, QStringLiteral("pw2"), QStringLiteral("pin")));
    CHECK(session.entries()->rowCount() == 2);
  }

  Session again{path, fast_passes, fast_memory_kib};
  CHECK(again.vaultExists());
  REQUIRE(again.open(QStringLiteral("correct-horse-staple-7")));
  REQUIRE(again.entries()->rowCount() == 2);

  const QVariantMap bank = again.entry(0);
  CHECK(bank.value(QStringLiteral("title")) == QStringLiteral("Bank"));
  CHECK(bank.value(QStringLiteral("password")) == QStringLiteral("pw1"));
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("wrong password shows an error and stays locked")
{
  QTemporaryDir folder;
  REQUIRE(folder.isValid());
  const QString path = folder.filePath(QStringLiteral("vault.epmv"));
  {
    Session session{path, fast_passes, fast_memory_kib};
    REQUIRE(session.create(QStringLiteral("correct-horse-staple-7"), QStringLiteral("correct-horse-staple-7")));
  }

  Session again{path, fast_passes, fast_memory_kib};
  CHECK_FALSE(again.open(QStringLiteral("wrong-pass")));
  CHECK_FALSE(again.unlocked());
  CHECK_FALSE(again.error().isEmpty());
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("restore the previous version after the vault file is damaged")
{
  QTemporaryDir folder;
  REQUIRE(folder.isValid());
  const QString name = QStringLiteral("vault.epmv");
  const QString path = folder.filePath(name);
  const QString password = QStringLiteral("correct-horse-staple-7");
  Session session{path, fast_passes, fast_memory_kib};
  REQUIRE(session.create(password, password));
  REQUIRE(session.saveEntry(-1, QStringLiteral("first"), {}, {}, QStringLiteral("pw1"), {}));
  REQUIRE(session.saveEntry(-1, QStringLiteral("second"), {}, {}, QStringLiteral("pw2"), {}));
  CHECK(session.backupExists());
  session.lock();

  {
    QFile file{path};
    REQUIRE(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    REQUIRE(file.write("garbage") == 7);
  }
  CHECK_FALSE(session.open(password));
  CHECK_FALSE(session.unlocked());
  CHECK(session.backupInfo(QStringLiteral("wrong-pass")).isEmpty());
  CHECK(session.error() == QStringLiteral("The password does not open the backup."));

  const QVariantMap info = session.backupInfo(password);
  CHECK(info.value(QStringLiteral("entries")).toInt() == 1);
  CHECK(QDateTime::fromString(info.value(QStringLiteral("saved")).toString(), QStringLiteral("yyyy-MM-dd HH:mm"))
            .isValid());
  CHECK(session.error().isEmpty());
  REQUIRE(session.restoreBackup(password));
  CHECK(session.unlocked());
  REQUIRE(session.entries()->rowCount() == 1);
  CHECK(session.entry(0).value(QStringLiteral("title")) == QStringLiteral("first"));
  CHECK_FALSE(QDir{folder.path()}.entryList({name + QStringLiteral(".replaced-*")}, QDir::Files).isEmpty());
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("no backup")
{
  QTemporaryDir folder;
  REQUIRE(folder.isValid());
  const QString password = QStringLiteral("correct-horse-staple-7");
  Session session{folder.filePath(QStringLiteral("vault.epmv")), fast_passes, fast_memory_kib};
  REQUIRE(session.create(password, password));
  CHECK_FALSE(session.backupExists());
  CHECK(session.backupInfo(password).isEmpty());
  CHECK(session.error() == QStringLiteral("There is no backup."));
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("edit, delete, search and generate")
{
  QTemporaryDir folder;
  REQUIRE(folder.isValid());
  Session session{folder.filePath(QStringLiteral("vault.epmv")), fast_passes, fast_memory_kib};
  REQUIRE(session.create(QStringLiteral("correct-horse-staple-7"), QStringLiteral("correct-horse-staple-7")));
  REQUIRE(session.saveEntry(-1, QStringLiteral("Bank"), {}, {}, QStringLiteral("pw1"), {}));
  REQUIRE(session.saveEntry(-1, QStringLiteral("Mail"), {}, {}, QStringLiteral("pw2"), {}));

  REQUIRE(session.saveEntry(0, QStringLiteral("My Bank"), {}, {}, QStringLiteral("pw1"), {}));
  const QVariantMap edited = session.entry(0);
  CHECK(edited.value(QStringLiteral("title")) == QStringLiteral("My Bank"));

  session.setFilter(QStringLiteral("mail"));
  CHECK(session.entries()->rowCount() == 1);
  session.setFilter({});
  REQUIRE(session.removeEntry(0));
  CHECK(session.entries()->rowCount() == 1);

  const QString generated = session.generatePassword();
  CHECK(generated.size() == 20);

  CHECK_FALSE(session.create(QStringLiteral("short"), QStringLiteral("short")));
  CHECK(session.error() == QStringLiteral("Use at least 12 characters."));
  session.lock();
  CHECK_FALSE(session.unlocked());
  CHECK(session.entries()->rowCount() == 0);
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("create rejects a common master password")
{
  QTemporaryDir folder;
  REQUIRE(folder.isValid());
  Session session{folder.filePath(QStringLiteral("vault.epmv")), fast_passes, fast_memory_kib};

  CHECK_FALSE(session.create(QStringLiteral("Password123!"), QStringLiteral("Password123!")));
  CHECK(session.error() == QStringLiteral("This password is too common. Choose another one."));
  CHECK_FALSE(session.vaultExists());
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("master hint and passphrase suggestion")
{
  QTemporaryDir folder;
  REQUIRE(folder.isValid());
  Session session{folder.filePath(QStringLiteral("vault.epmv")), fast_passes, fast_memory_kib};

  CHECK(session.masterHint(QStringLiteral("")).isEmpty());
  CHECK(session.masterHint(QStringLiteral("Password123!")) ==
        QStringLiteral("This password is too common. Choose another one."));
  CHECK(session.masterHint(QStringLiteral("correct-horse-staple-7")).isEmpty());
  const QString phrase = session.suggestPassphrase();
  REQUIRE_FALSE(phrase.isEmpty());
  CHECK(session.masterHint(phrase).isEmpty());
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("report lists weak and reused passwords")
{
  QTemporaryDir folder;
  REQUIRE(folder.isValid());
  Session session{folder.filePath(QStringLiteral("vault.epmv")), fast_passes, fast_memory_kib};
  REQUIRE(session.create(QStringLiteral("correct-horse-staple-7"), QStringLiteral("correct-horse-staple-7")));
  REQUIRE(session.saveEntry(-1, QStringLiteral("Bank"), {}, {}, QStringLiteral("same"), {}));
  REQUIRE(session.saveEntry(-1, QStringLiteral("Mail"), {}, {}, QStringLiteral("same"), {}));

  const QVariantList findings = session.report();
  CHECK(findings.size() == 4);
  const QVariantMap first = findings.at(0).toMap();
  CHECK(first.value(QStringLiteral("title")) == QStringLiteral("Bank"));
  CHECK(first.value(QStringLiteral("issue")) == QStringLiteral("weak"));
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("vault locks itself after the idle time")
{
  int argc = 0;
  QCoreApplication application{argc, nullptr};
  QTemporaryDir folder;
  REQUIRE(folder.isValid());
  constexpr int auto_lock_ms = 50;
  Session session{folder.filePath(QStringLiteral("vault.epmv")), fast_passes, fast_memory_kib, auto_lock_ms};
  REQUIRE(session.create(QStringLiteral("correct-horse-staple-7"), QStringLiteral("correct-horse-staple-7")));
  REQUIRE(session.unlocked());

  QElapsedTimer clock;
  clock.start();
  while (session.unlocked())
  {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    if (clock.elapsed() > 5000)
    {
      break;
    }
  }
  CHECK_FALSE(session.unlocked());
  CHECK(session.entries()->rowCount() == 0);
}

// ---------------------------------------------------------------------------------------------------------------------
