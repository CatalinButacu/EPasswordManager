#include <epm/app/session.hpp>

#include <QClipboard>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QGuiApplication>
#include <QString>
#include <QTemporaryDir>
#include <QVariantList>
#include <QVariantMap>

#include <catch2/catch_test_macros.hpp>

using epm::app::Session;
using epm::app::EntryModel;

namespace
{
  constexpr std::uint32_t fast_passes = 1;
  constexpr std::uint32_t fast_memory_kib = 32;

  const auto master_password = QStringLiteral("correct-horse-staple-7");

  auto row_count(const Session& session) -> int
  {
    const auto* entries = session.entries();
    return entries->rowCount();
  }

  // -----------------------------------------------------------------------------------------------

  auto entry_id(const Session& session, int row) -> QString
  {
    const auto* model = session.entries();
    const auto id = model->data(model->index(row, 0), EntryModel::EntryIdRole);
    return id.toString();
  }

  // -----------------------------------------------------------------------------------------------

#ifndef Q_OS_ANDROID
  auto wait_for(int delayMs) -> void
  {
    QEventLoop loop;
    QTimer::singleShot(delayMs, Qt::PreciseTimer, &loop, &QEventLoop::quit);
    loop.exec();
  }
#endif
}

TEST_CASE("create, add two entries, close, reopen")
{
  QTemporaryDir folder;
  REQUIRE(folder.isValid());
  const QString path = folder.filePath(QStringLiteral("vault.epmv"));

  {
    Session session{path, fast_passes, fast_memory_kib};
    CHECK_FALSE(session.vaultExists());
    REQUIRE(session.create(master_password, master_password));
    CHECK(session.unlocked());

    REQUIRE(session.saveEntry({}, QStringLiteral("Bank"), QStringLiteral("me"), {},
                              QStringLiteral("pw1"), {}));
    REQUIRE(session.saveEntry({}, QStringLiteral("Mail"), {}, {},
                              QStringLiteral("pw2"), QStringLiteral("pin")));
    CHECK(row_count(session) == 2);
  }

  Session again{path, fast_passes, fast_memory_kib};
  CHECK(again.vaultExists());
  REQUIRE(again.open(master_password));
  REQUIRE(row_count(again) == 2);

  const auto id = entry_id(again, 0);
  const QVariantMap bank = again.entry(id);
  CHECK(bank.value(QStringLiteral("id")) == id);
  CHECK(bank.value(QStringLiteral("title")) == QStringLiteral("Bank"));
  CHECK(bank.value(QStringLiteral("password")) == QStringLiteral("pw1"));
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("wrong password shows an error and stays locked")
{
  QTemporaryDir folder;
  REQUIRE(folder.isValid());
  const QString path = folder.filePath(QStringLiteral("vault.epmv"));
  {
    Session session{path, fast_passes, fast_memory_kib};
    REQUIRE(session.create(master_password, master_password));
  }

  Session again{path, fast_passes, fast_memory_kib};
  CHECK_FALSE(again.open(QStringLiteral("wrong-pass")));
  CHECK_FALSE(again.unlocked());
  const auto error = again.error();
  CHECK_FALSE(error.isEmpty());
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("restore the previous version after the vault file is damaged")
{
  QTemporaryDir folder;
  REQUIRE(folder.isValid());
  const QString name = QStringLiteral("vault.epmv");
  const QString path = folder.filePath(name);
  Session session{path, fast_passes, fast_memory_kib};
  REQUIRE(session.create(master_password, master_password));

  REQUIRE(session.saveEntry({}, QStringLiteral("first"), {}, {}, QStringLiteral("pw1"), {}));
  REQUIRE(session.saveEntry({}, QStringLiteral("second"), {}, {}, QStringLiteral("pw2"), {}));
  CHECK(session.backupExists());
  session.lock();

  {
    QFile file{path};
    REQUIRE(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    REQUIRE(file.write("garbage") == 7);
  }
  CHECK_FALSE(session.open(master_password));
  CHECK_FALSE(session.unlocked());
  const auto wrong_password_info = session.backupInfo(QStringLiteral("wrong-pass"));
  CHECK(wrong_password_info.isEmpty());
  CHECK(session.error() == QStringLiteral("The password does not open the backup."));

  const QVariantMap info = session.backupInfo(master_password);
  const auto count = info.value(QStringLiteral("entries"));
  CHECK(count.toInt() == 1);
  const auto saved = info.value(QStringLiteral("saved"));
  const auto date = QDateTime::fromString(saved.toString(), QStringLiteral("yyyy-MM-dd HH:mm"));
  CHECK(date.isValid());
  const auto error = session.error();
  CHECK(error.isEmpty());

  REQUIRE(session.restoreBackup(master_password));
  CHECK(session.unlocked());
  REQUIRE(row_count(session) == 1);
  const auto first = session.entry(entry_id(session, 0));
  CHECK(first.value(QStringLiteral("title")) == QStringLiteral("first"));

  const QDir vault_folder{folder.path()};
  const auto replaced = vault_folder.entryList({name + QStringLiteral(".replaced-*")}, QDir::Files);
  CHECK_FALSE(replaced.isEmpty());
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("no backup")
{
  QTemporaryDir folder;
  REQUIRE(folder.isValid());
  Session session{folder.filePath(QStringLiteral("vault.epmv")), fast_passes, fast_memory_kib};
  REQUIRE(session.create(master_password, master_password));
  CHECK_FALSE(session.backupExists());
  const auto info = session.backupInfo(master_password);
  CHECK(info.isEmpty());
  CHECK(session.error() == QStringLiteral("There is no backup."));
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("edit, delete, search and generate")
{
  QTemporaryDir folder;
  REQUIRE(folder.isValid());
  Session session{folder.filePath(QStringLiteral("vault.epmv")), fast_passes, fast_memory_kib};
  REQUIRE(session.create(master_password, master_password));
  REQUIRE(session.saveEntry({}, QStringLiteral("Bank"), {}, {}, QStringLiteral("pw1"), {}));
  REQUIRE(session.saveEntry({}, QStringLiteral("Mail"), {}, {}, QStringLiteral("pw2"), {}));

  const auto id = entry_id(session, 0);
  REQUIRE(session.saveEntry(id, QStringLiteral("My Bank"), {}, {}, QStringLiteral("pw1"), {}));
  const QVariantMap edited = session.entry(id);
  CHECK(edited.value(QStringLiteral("title")) == QStringLiteral("My Bank"));

  session.setFilter(QStringLiteral("mail"));
  CHECK(row_count(session) == 1);
  session.setFilter({});
  REQUIRE(session.removeEntry(id));
  CHECK(row_count(session) == 1);

  const QString generated = session.generatePassword();
  CHECK(generated.size() == 20);

  CHECK_FALSE(session.create(QStringLiteral("short"), QStringLiteral("short")));
  CHECK(session.error() == QStringLiteral("Use at least 12 characters."));
  session.lock();
  CHECK_FALSE(session.unlocked());
  CHECK(row_count(session) == 0);
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("create rejects a common master password")
{
  QTemporaryDir folder;
  REQUIRE(folder.isValid());
  Session session{folder.filePath(QStringLiteral("vault.epmv")), fast_passes, fast_memory_kib};

  CHECK_FALSE(session.create(QStringLiteral("Password123!"), QStringLiteral("Password123!")));
  CHECK(session.error() == QStringLiteral("This password is too common. Choose another one."));
  CHECK_FALSE(session.vaultExists());
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("master hint and passphrase suggestion")
{
  QTemporaryDir folder;
  REQUIRE(folder.isValid());
  Session session{folder.filePath(QStringLiteral("vault.epmv")), fast_passes, fast_memory_kib};

  const auto empty_hint = session.masterHint(QStringLiteral(""));
  CHECK(empty_hint.isEmpty());
  CHECK(session.masterHint(QStringLiteral("Password123!")) ==
        QStringLiteral("This password is too common. Choose another one."));
  const auto master_hint = session.masterHint(master_password);
  CHECK(master_hint.isEmpty());

  const QString phrase = session.suggestPassphrase();
  REQUIRE_FALSE(phrase.isEmpty());
  const auto phrase_hint = session.masterHint(phrase);
  CHECK(phrase_hint.isEmpty());
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("report lists weak and reused passwords")
{
  QTemporaryDir folder;
  REQUIRE(folder.isValid());
  Session session{folder.filePath(QStringLiteral("vault.epmv")), fast_passes, fast_memory_kib};
  REQUIRE(session.create(master_password, master_password));
  REQUIRE(session.saveEntry({}, QStringLiteral("Bank"), {}, {}, QStringLiteral("same"), {}));
  REQUIRE(session.saveEntry({}, QStringLiteral("Mail"), {}, {}, QStringLiteral("same"), {}));

  const QVariantList findings = session.report();
  CHECK(findings.size() == 4);
  const auto finding = findings.at(0);
  const QVariantMap first = finding.toMap();
  CHECK(first.value(QStringLiteral("title")) == QStringLiteral("Bank"));
  CHECK(first.value(QStringLiteral("issue")) == QStringLiteral("weak"));
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("vault locks itself after the idle time")
{
  int argc = 0;
  QCoreApplication application{argc, nullptr};

  QTemporaryDir folder;
  REQUIRE(folder.isValid());
  constexpr int auto_lock_ms = 50;
  const auto path = folder.filePath(QStringLiteral("vault.epmv"));
  Session session{path, fast_passes, fast_memory_kib, auto_lock_ms};
  REQUIRE(session.create(master_password, master_password));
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
  CHECK(row_count(session) == 0);
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("locking an already locked vault does not signal a session change")
{
  QTemporaryDir folder;
  REQUIRE(folder.isValid());
  Session session{folder.filePath(QStringLiteral("vault.epmv")), fast_passes, fast_memory_kib};
  int changes = 0;
  QObject::connect(&session, &Session::unlockedChanged, &session,
                   [&changes]() -> void { ++changes; });

  session.lock();
  CHECK(changes == 0);
  REQUIRE(session.create(master_password, master_password));
  session.lock();
  CHECK(changes == 2);
  session.lock();
  CHECK(changes == 2);
}

// -------------------------------------------------------------------------------------------------

#ifndef Q_OS_ANDROID
TEST_CASE("copying another secret restarts the clipboard clear timer")
{
  char name[] = "epm_app_tests";
  char platform[] = "-platform";
  char offscreen[] = "offscreen";
  char* argv[]{name, platform, offscreen, nullptr};
  int argc = 3;
  QGuiApplication application{argc, argv};
  auto* clipboard = QGuiApplication::clipboard();

  constexpr int idle_ms = 5000;
  constexpr int clear_ms = 400;
  Session session{{}, fast_passes, fast_memory_kib, idle_ms, nullptr, clear_ms};
  session.copySecret(QStringLiteral("first"));
  wait_for(200);
  session.copySecret(QStringLiteral("second"));
  wait_for(300);
  CHECK(clipboard->text() == QStringLiteral("second"));

  wait_for(200);
  const auto cleared = clipboard->text();
  CHECK(cleared.isEmpty());
}
#endif
