#include <epm/app/session.hpp>

#include <QCoreApplication>
#include <QElapsedTimer>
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
    REQUIRE(session.create(QStringLiteral("master-pass"), QStringLiteral("master-pass")));
    CHECK(session.unlocked());
    REQUIRE(session.saveEntry(-1, QStringLiteral("Bank"), QStringLiteral("me"), {}, QStringLiteral("pw1"), {}));
    REQUIRE(session.saveEntry(-1, QStringLiteral("Mail"), {}, {}, QStringLiteral("pw2"), QStringLiteral("pin")));
    CHECK(session.entries()->rowCount() == 2);
  }

  Session again{path, fast_passes, fast_memory_kib};
  CHECK(again.vaultExists());
  REQUIRE(again.open(QStringLiteral("master-pass")));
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
    REQUIRE(session.create(QStringLiteral("master-pass"), QStringLiteral("master-pass")));
  }

  Session again{path, fast_passes, fast_memory_kib};
  CHECK_FALSE(again.open(QStringLiteral("wrong-pass")));
  CHECK_FALSE(again.unlocked());
  CHECK_FALSE(again.error().isEmpty());
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("edit, delete, search and generate")
{
  QTemporaryDir folder;
  REQUIRE(folder.isValid());
  Session session{folder.filePath(QStringLiteral("vault.epmv")), fast_passes, fast_memory_kib};
  REQUIRE(session.create(QStringLiteral("master-pass"), QStringLiteral("master-pass")));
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
  session.lock();
  CHECK_FALSE(session.unlocked());
  CHECK(session.entries()->rowCount() == 0);
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("report lists weak and reused passwords")
{
  QTemporaryDir folder;
  REQUIRE(folder.isValid());
  Session session{folder.filePath(QStringLiteral("vault.epmv")), fast_passes, fast_memory_kib};
  REQUIRE(session.create(QStringLiteral("master-pass"), QStringLiteral("master-pass")));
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
  REQUIRE(session.create(QStringLiteral("master-pass"), QStringLiteral("master-pass")));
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
