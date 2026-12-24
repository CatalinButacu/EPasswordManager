#include <expected>
#include <string_view>
#include <system_error>

#include <catch2/catch_test_macros.hpp>

import epm.crypto;
import epm.health;

using epm::health::check_master;
using epm::health::generate_passphrase;
using epm::health::MasterIssue;

// ---------------------------------------------------------------------------------------------------------------------

static auto check(std::string_view text) -> MasterIssue
{
  const epm::crypto::SecretText password(text.begin(), text.end());
  return check_master(password);
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("master password must meet length and strength requirements")
{
  CHECK(check("short1!A") == MasterIssue::too_short);
  CHECK(check("abcdefghijkl") == MasterIssue::too_weak);
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("master password cannot be common or have a trivial base")
{
  CHECK(check("aaaaaaaaaaaaaaaa") == MasterIssue::common);
  CHECK(check("Unbelievable") == MasterIssue::common);
  CHECK(check("Password123!") == MasterIssue::common);
  CHECK(check("!!Dragon2024!!") == MasterIssue::common);
  CHECK(check("1234567890!#$%&*") == MasterIssue::common);
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("master password accepts strong passwords and passphrases")
{
  CHECK(check("correct-horse-battery-staple") == MasterIssue::none);
  CHECK(check("q7#Lm2$vX9pZ") == MasterIssue::none);

  const auto phrase = generate_passphrase();
  REQUIRE(phrase.has_value());
  CHECK(check_master(*phrase) == MasterIssue::none);
}

// ---------------------------------------------------------------------------------------------------------------------
