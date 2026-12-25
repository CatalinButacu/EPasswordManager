// Desktop vault-folder lock and activation tests.
#include <epm/app/instance_guard.hpp>

#include <QCoreApplication>
#include <QEventLoop>
#include <QMetaObject>
#include <QTemporaryDir>

#include <future>

#include <catch2/catch_test_macros.hpp>

using epm::app::InstanceGuard;

namespace
{
  auto notifyWithEventLoop(const InstanceGuard& contender) -> bool
  {
    QEventLoop loop;
    auto notified = std::async(std::launch::async, [&]() -> bool
    {
      const bool shown = contender.requestShow();
      QMetaObject::invokeMethod(&loop, &QEventLoop::quit, Qt::QueuedConnection);
      return shown;
    });
    loop.exec();
    return notified.get();
  }
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("a second instance activates the vault owner and the lock is released on exit")
{
  int argc = 0;
  const QCoreApplication application{argc, nullptr};
  const QTemporaryDir folder;
  REQUIRE(folder.isValid());
  const auto directory = folder.path();

  {
    InstanceGuard owner{directory};
    REQUIRE(owner.tryLock() == QLockFile::NoError);
    REQUIRE(owner.listen());
    int shown = 0;
    QObject::connect(&owner, &InstanceGuard::showRequested, &owner,
                     [&shown]() -> void { ++shown; });

    InstanceGuard contender{directory};
    REQUIRE(contender.tryLock() == QLockFile::LockFailedError);
    CHECK(notifyWithEventLoop(contender));
    CHECK(shown == 1);
  }

  InstanceGuard replacement{directory};
  CHECK(replacement.tryLock() == QLockFile::NoError);
  CHECK(replacement.listen());
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("different vault folders allow independent instances")
{
  int argc = 0;
  const QCoreApplication application{argc, nullptr};
  const QTemporaryDir firstFolder;
  const QTemporaryDir secondFolder;
  REQUIRE(firstFolder.isValid());
  REQUIRE(secondFolder.isValid());

  InstanceGuard first{firstFolder.path()};
  InstanceGuard second{secondFolder.path()};
  REQUIRE(first.tryLock() == QLockFile::NoError);
  REQUIRE(second.tryLock() == QLockFile::NoError);
  CHECK(first.listen());
  CHECK(second.listen());
}
