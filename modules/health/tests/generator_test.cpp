#include <algorithm>
#include <expected>
#include <string_view>
#include <system_error>

#include <catch2/catch_test_macros.hpp>

import epm.crypto;
import epm.health;

using epm::crypto::SecretText;
using epm::health::generate_password;
using epm::health::PasswordRules;

// ---------------------------------------------------------------------------------------------------------------------

static_assert(epm::health::is_valid(PasswordRules{}));
static_assert(!epm::health::is_valid(PasswordRules{.lower = false, .upper = false, .digits = false, .symbols = false}));
static_assert(!epm::health::is_valid(PasswordRules{.length = 3}));
static_assert(epm::health::set_count(PasswordRules{.symbols = false}) == 3);

// ---------------------------------------------------------------------------------------------------------------------

namespace
{
  auto contains_any(const SecretText& text, std::string_view set) -> bool
  {
    const auto in_set = [set](char c) -> bool
    {
      return set.find(c) != std::string_view::npos;
    };
    return std::ranges::any_of(text, in_set);
  }
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("default password has 20 characters from every set")
{
  const auto password = generate_password();
  REQUIRE(password.has_value());
  CHECK(password->size() == 20);
  CHECK(contains_any(*password, epm::health::lower_letters));
  CHECK(contains_any(*password, epm::health::upper_letters));
  CHECK(contains_any(*password, epm::health::digit_characters));
  CHECK(contains_any(*password, epm::health::symbol_characters));
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("password uses only the chosen sets")
{
  const PasswordRules digits_only{.length = 8, .lower = false, .upper = false, .symbols = false};
  const auto password = generate_password(digits_only);
  REQUIRE(password.has_value());
  CHECK(password->size() == 8);

  const auto is_digit = [](char c) -> bool
  {
    return epm::health::digit_characters.find(c) != std::string_view::npos;
  };
  CHECK(std::ranges::all_of(*password, is_digit));
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("two passwords differ")
{
  const auto first = generate_password();
  const auto second = generate_password();
  REQUIRE(first.has_value());
  REQUIRE(second.has_value());
  CHECK(*first != *second);
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("invalid rules are rejected")
{
  const auto invalid_argument = std::unexpected(std::errc::invalid_argument);
  CHECK(generate_password(PasswordRules{.length = 2}) == invalid_argument);
}

// ---------------------------------------------------------------------------------------------------------------------
