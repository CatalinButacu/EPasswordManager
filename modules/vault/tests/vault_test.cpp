#include <expected>
#include <string_view>
#include <system_error>

#include <catch2/catch_test_macros.hpp>

import epm.crypto;
import epm.vault;

using epm::vault::Entry;
using epm::vault::Vault;

// -------------------------------------------------------------------------------------------------

namespace
{
  auto secret(std::string_view text) -> epm::crypto::SecretText
  {
    return {text.begin(), text.end()};
  }
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("add then find")
{
  Vault vault;
  const auto id = vault.add(Entry{.title = "Bank", .username = "me", .password = secret("pw")});
  REQUIRE(id.has_value());

  const Entry* entry = vault.find(*id);
  REQUIRE(entry != nullptr);
  CHECK(entry->title == "Bank");
  const auto created = entry->created.time_since_epoch();
  CHECK(created.count() > 0);
  CHECK(entry->changed == entry->created);
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("update keeps created time")
{
  Vault vault;
  const auto id = vault.add(Entry{.title = "Bank"});
  REQUIRE(id.has_value());
  const auto updated = vault.update(Entry{.id = *id, .title = "My Bank"});
  REQUIRE(updated.has_value());

  const Entry* entry = vault.find(*id);
  REQUIRE(entry != nullptr);
  CHECK(entry->title == "My Bank");
  const auto created = entry->created.time_since_epoch();
  CHECK(created.count() > 0);

  const auto invalid_argument = std::unexpected(std::errc::invalid_argument);
  CHECK(vault.update(Entry{.title = "nobody"}) == invalid_argument);
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("remove leaves a cleared tombstone")
{
  Vault vault;
  const auto id = vault.add(Entry{.title = "Bank", .password = secret("pw")});
  REQUIRE(id.has_value());
  const auto removed = vault.remove(*id);
  REQUIRE(removed.has_value());

  const Entry* entry = vault.find(*id);
  REQUIRE(entry != nullptr);
  CHECK(entry->deleted);
  CHECK(entry->title.empty());
  CHECK(entry->password.empty());
  const auto live = vault.search("");
  CHECK(live.empty());

  const auto removed_again = vault.remove(*id);
  CHECK_FALSE(removed_again.has_value());
  const auto updated = vault.update(Entry{.id = *id});
  CHECK_FALSE(updated.has_value());
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("search ignores case")
{
  Vault vault;
  const auto bank = vault.add(Entry{.title = "Bank", .url = "https://bank.example"});
  REQUIRE(bank.has_value());
  const auto mail = vault.add(Entry{.title = "Mail", .username = "Me@Mail.example"});
  REQUIRE(mail.has_value());

  const auto banks = vault.search("BANK");
  CHECK(banks.size() == 1);
  const auto mailboxes = vault.search("me@mail");
  CHECK(mailboxes.size() == 1);
  const auto examples = vault.search("example");
  CHECK(examples.size() == 2);

  const auto all = vault.search("");
  CHECK(all.size() == 2);
  const auto unmatched = vault.search("zzz");
  CHECK(unmatched.empty());
}

// -------------------------------------------------------------------------------------------------
