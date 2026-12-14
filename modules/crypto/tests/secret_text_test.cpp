#include <epm/crypto/secret_text.hpp>

#include <algorithm>
#include <array>
#include <list>
#include <string>
#include <string_view>

#include <catch2/catch_test_macros.hpp>

using epm::crypto::SecretText;
using epm::crypto::Wipeable;
using epm::crypto::WipeableRange;

// ---------------------------------------------------------------------------------------------------------------------

static_assert(Wipeable<char>);
static_assert(!Wipeable<std::string>);
static_assert(WipeableRange<std::array<int, 4>>);
static_assert(WipeableRange<SecretText>);
static_assert(!WipeableRange<std::list<char>>);

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("wipe range zeroes every element")
{
  std::array<int, 4> data{1, 2, 3, 4};
  epm::crypto::wipe(data);

  const auto is_zero = [](int value) -> bool
  {
    return value == 0;
  };
  CHECK(std::ranges::all_of(data, is_zero));
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("wipe zeroes memory")
{
  std::array<char, 8> data{'s', 'e', 'c', 'r', 'e', 't', '!', '!'};
  epm::crypto::wipe(data.data(), data.size());

  const auto is_zero = [](char c) -> bool
  {
    return c == 0;
  };
  CHECK(std::ranges::all_of(data, is_zero));
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("secret text keeps content when it grows")
{
  constexpr std::string_view password = "correct horse battery staple";
  SecretText text(password.begin(), password.end());
  for (int i = 0; i < 100; ++i)
  {
    text.push_back('x');
  }

  const SecretText copy = text;
  const std::string_view start{text.data(), password.size()};
  CHECK(start == password);
  CHECK(copy == text);
}

// ---------------------------------------------------------------------------------------------------------------------
