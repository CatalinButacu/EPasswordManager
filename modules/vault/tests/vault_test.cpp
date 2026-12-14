#include <expected>
#include <string_view>
#include <system_error>

#include <catch2/catch_test_macros.hpp>

import epm.crypto;
import epm.vault;

using epm::vault::Entry;
using epm::vault::Vault;

// ---------------------------------------------------------------------------------------------------------------------

namespace
{
  auto secret(std::string_view text) -> epm::crypto::SecretText
  {
    return {text.begin(), text.end()};
  }
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("add then find")
{
  Vault vault;
  const auto id = vault.add(Entry{.title = "Bank", .username = "me", .password = secret("pw")});
  REQUIRE(id.has_value());

  const Entry* entry = vault.find(*id);
  REQUIRE(entry != nullptr);
  CHECK(entry->title == "Bank");
  CHECK(entry->created.time_since_epoch().count() > 0);
  CHECK(entry->changed == entry->created);
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("update keeps created time")
{
  Vault vault;
  const auto id = vault.add(Entry{.title = "Bank"});
  REQUIRE(id.has_value());
  REQUIRE(vault.update(Entry{.id = *id, .title = "My Bank"}).has_value());

  const Entry* entry = vault.find(*id);
  REQUIRE(entry != nullptr);
  CHECK(entry->title == "My Bank");
  CHECK(entry->created.time_since_epoch().count() > 0);

  const auto invalid_argument = std::unexpected(std::errc::invalid_argument);
  CHECK(vault.update(Entry{.title = "nobody"}) == invalid_argument);
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("remove leaves a cleared tombstone")
{
  Vault vault;
  const auto id = vault.add(Entry{.title = "Bank", .password = secret("pw")});
  REQUIRE(id.has_value());
  REQUIRE(vault.remove(*id).has_value());

  const Entry* entry = vault.find(*id);
  REQUIRE(entry != nullptr);
  CHECK(entry->deleted);
  CHECK(entry->title.empty());
  CHECK(entry->password.empty());
  CHECK(vault.search("").empty());
  CHECK_FALSE(vault.remove(*id).has_value());
  CHECK_FALSE(vault.update(Entry{.id = *id}).has_value());
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("search ignores case")
{
  Vault vault;
  REQUIRE(vault.add(Entry{.title = "Bank", .url = "https://bank.example"}).has_value());
  REQUIRE(vault.add(Entry{.title = "Mail", .username = "Me@Mail.example"}).has_value());
  CHECK(vault.search("BANK").size() == 1);
  CHECK(vault.search("me@mail").size() == 1);
  CHECK(vault.search("example").size() == 2);
  CHECK(vault.search("").size() == 2);
  CHECK(vault.search("zzz").empty());
}

// ---------------------------------------------------------------------------------------------------------------------
