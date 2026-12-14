#include <epm/crypto/secret_text.hpp>

#include <algorithm>
#include <array>
#include <string_view>

#include <catch2/catch_test_macros.hpp>

using epm::crypto::SecretText;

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
