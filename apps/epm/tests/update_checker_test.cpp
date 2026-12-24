#include <epm/app/update_checker.hpp>

#include <QHash>
#include <QList>
#include <QSettings>
#include <QTemporaryDir>
#include <QVariant>
#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <utility>

#include <catch2/catch_test_macros.hpp>

import epm.crypto;

using epm::app::UpdateChecker;

// ---------------------------------------------------------------------------------------------------------------------

namespace
{
  struct FakeFetch
  {
    QHash<QString, std::optional<QByteArray>> replies;
    QList<QUrl> urls;
    QList<qint64> limits;

    auto fetch() -> UpdateChecker::Fetch
    {
      return [this](const QUrl& url, qint64 maxBytes, UpdateChecker::Reply reply) -> void
      {
        urls.append(url);
        limits.append(maxBytes);
        reply(replies.value(url.fileName()));
      };
    }
  };

  // -------------------------------------------------------------------------------------------------------------------

  template <std::size_t Size>
  auto toByteArray(const std::array<std::byte, Size>& bytes) -> QByteArray
  {
    return QByteArray{reinterpret_cast<const char*>(bytes.data()), static_cast<qsizetype>(bytes.size())};
  }
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("update checks require a public key and consent")
{
  QTemporaryDir folder;
  REQUIRE(folder.isValid());
  QSettings settings{folder.filePath(QStringLiteral("updates.ini")), QSettings::IniFormat};
  FakeFetch fake;
  const auto keys = epm::crypto::make_sign_keys();
  REQUIRE(keys.has_value());
  const QString key = QString::fromLatin1(toByteArray(keys->public_key).toHex());
  const QString version = QStringLiteral("0.1.0");

  SECTION("no key disables checks even with consent")
  {
    settings.setValue(QStringLiteral("updates/enabled"), true);
    UpdateChecker updates{settings, {}, version, fake.fetch()};
    CHECK_FALSE(updates.available());
    updates.checkNow();
    CHECK(fake.urls.isEmpty());
  }

  SECTION("invalid key or current version is unavailable")
  {
    UpdateChecker badKey{settings, key.first(63) + QStringLiteral("!"), version, fake.fetch()};
    UpdateChecker badVersion{settings, key, QStringLiteral("0.1"), fake.fetch()};
    CHECK_FALSE(badKey.available());
    CHECK_FALSE(badVersion.available());
  }

  SECTION("consent is stored and only opting in fetches")
  {
    UpdateChecker updates{settings, key, version, fake.fetch()};
    CHECK(updates.available());
    CHECK_FALSE(updates.asked());
    CHECK_FALSE(updates.enabled());
    updates.checkNow();
    CHECK(fake.urls.isEmpty());

    updates.setEnabled(false);
    CHECK(updates.asked());
    CHECK_FALSE(updates.enabled());
    CHECK(settings.value(QStringLiteral("updates/asked")).toBool());
    CHECK(settings.contains(QStringLiteral("updates/enabled")));
    CHECK_FALSE(settings.value(QStringLiteral("updates/enabled")).toBool());
    updates.checkNow();
    CHECK(fake.urls.isEmpty());

    updates.setEnabled(true);
    CHECK(updates.enabled());
    CHECK(settings.value(QStringLiteral("updates/enabled")).toBool());
    CHECK(fake.urls.size() == 1);
  }
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("an update reply after destruction is ignored")
{
  QTemporaryDir folder;
  REQUIRE(folder.isValid());
  QSettings settings{folder.filePath(QStringLiteral("updates.ini")), QSettings::IniFormat};
  const auto keys = epm::crypto::make_sign_keys();
  REQUIRE(keys.has_value());
  const QString key = QString::fromLatin1(toByteArray(keys->public_key).toHex());
  UpdateChecker::Reply pending;
  QList<QUrl> urls;

  {
    UpdateChecker updates{settings, key, QStringLiteral("0.1.0"),
                          [&pending, &urls](const QUrl& url, qint64, UpdateChecker::Reply reply) -> void
                          {
                            urls.append(url);
                            pending = std::move(reply);
                          }};
    updates.setEnabled(true);
    REQUIRE(urls.size() == 1);
    REQUIRE(static_cast<bool>(pending));
  }

  const auto reply = std::move(pending);
  reply(QByteArray{"manifest"});
  CHECK(urls.size() == 1);
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("updates require a newer signed manifest")
{
  QTemporaryDir folder;
  REQUIRE(folder.isValid());
  QSettings settings{folder.filePath(QStringLiteral("updates.ini")), QSettings::IniFormat};
  FakeFetch fake;
  const auto keys = epm::crypto::make_sign_keys();
  REQUIRE(keys.has_value());
  const QString key = QString::fromLatin1(toByteArray(keys->public_key).toHex());
  const QByteArray manifest{"product=EPasswordManager\n"
                            "version=0.2.0\n"
                            "url=https://example.com/update.zip\n"
                            "sha256=0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\n"
                            "notes=https://example.com/notes\n"};
  const auto bytes = std::as_bytes(std::span{manifest.constData(), static_cast<std::size_t>(manifest.size())});
  const auto signature = epm::crypto::sign(keys->secret.bytes(), bytes);
  REQUIRE(signature.has_value());
  fake.replies.insert(QStringLiteral("manifest"), manifest);
  fake.replies.insert(QStringLiteral("manifest.sig"), toByteArray(*signature));

  SECTION("newer signed version is shown and can be skipped")
  {
    UpdateChecker updates{settings, key, QStringLiteral("0.1.0"), fake.fetch()};
    updates.setEnabled(true);
    CHECK(updates.newVersion() == QStringLiteral("0.2.0"));
    CHECK(updates.notesUrl() == QStringLiteral("https://example.com/notes"));
    REQUIRE(fake.urls.size() == 2);
    CHECK(fake.urls.at(0).scheme() == QStringLiteral("https"));
    CHECK(fake.urls.at(0).host() == QStringLiteral("github.com"));
    CHECK(fake.urls.at(0).fileName() == QStringLiteral("manifest"));
    CHECK(fake.urls.at(1).fileName() == QStringLiteral("manifest.sig"));
    CHECK(fake.limits.at(0) == 4096);
    CHECK(fake.limits.at(1) == 64);

    updates.skip();
    CHECK(settings.value(QStringLiteral("updates/skipped")).toString() == QStringLiteral("0.2.0"));
    CHECK(updates.newVersion().isEmpty());
    CHECK(updates.notesUrl().isEmpty());
    updates.checkNow();
    CHECK(updates.newVersion().isEmpty());
    CHECK(updates.notesUrl().isEmpty());
  }

  SECTION("the current version is not shown")
  {
    UpdateChecker updates{settings, key, QStringLiteral("0.2.0"), fake.fetch()};
    updates.setEnabled(true);
    CHECK(updates.newVersion().isEmpty());
  }

  SECTION("a bad signature is rejected")
  {
    auto corrupted = *signature;
    corrupted.front() ^= std::byte{1};
    fake.replies.insert(QStringLiteral("manifest.sig"), toByteArray(corrupted));
    UpdateChecker updates{settings, key, QStringLiteral("0.1.0"), fake.fetch()};
    updates.setEnabled(true);
    CHECK(updates.newVersion().isEmpty());
  }

  SECTION("a missing signature is rejected")
  {
    fake.replies.insert(QStringLiteral("manifest.sig"), std::nullopt);
    UpdateChecker updates{settings, key, QStringLiteral("0.1.0"), fake.fetch()};
    updates.setEnabled(true);
    CHECK(updates.newVersion().isEmpty());
  }
}

// ---------------------------------------------------------------------------------------------------------------------
