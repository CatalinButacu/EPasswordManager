#include <algorithm>
#include <expected>
#include <system_error>

#include <catch2/catch_test_macros.hpp>

import epm.health;

using epm::health::generate_passphrase;
using epm::health::PassphraseRules;

// ---------------------------------------------------------------------------------------------------------------------

static_assert(epm::health::is_valid(PassphraseRules{}));
static_assert(!epm::health::is_valid(PassphraseRules{.words = 0}));

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("default passphrase has six words")
{
  const auto phrase = generate_passphrase();
  REQUIRE(phrase.has_value());
  CHECK(std::ranges::count(*phrase, '-') >= 5);

  const auto allowed = [](char c) -> bool
  {
    return (c >= 'a' && c <= 'z') || c == '-';
  };
  CHECK(std::ranges::all_of(*phrase, allowed));
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("separator is used between words")
{
  const auto phrase = generate_passphrase(PassphraseRules{.words = 4, .separator = ' '});
  REQUIRE(phrase.has_value());
  CHECK(std::ranges::count(*phrase, ' ') == 3);
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("two passphrases differ and zero words is rejected")
{
  const auto first = generate_passphrase();
  const auto second = generate_passphrase();
  REQUIRE(first.has_value());
  REQUIRE(second.has_value());
  CHECK(*first != *second);

  const auto invalid_argument = std::unexpected(std::errc::invalid_argument);
  CHECK(generate_passphrase(PassphraseRules{.words = 0}) == invalid_argument);
}

// ---------------------------------------------------------------------------------------------------------------------
