#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <system_error>

#include <catch2/catch_test_macros.hpp>

import epm.crypto;

using epm::crypto::fill_random;
using epm::crypto::random_index;

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("fill_random gives different values")
{
  std::array<std::byte, 32> first{};
  std::array<std::byte, 32> second{};
  REQUIRE(fill_random(first).has_value());
  REQUIRE(fill_random(second).has_value());

  const auto is_set = [](std::byte b) -> bool
  {
    return b != std::byte{0};
  };
  CHECK(std::ranges::any_of(first, is_set));
  CHECK(first != second);
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("fill_random accepts empty output")
{
  CHECK(fill_random(std::span<std::byte>{}).has_value());
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("random_index stays below the upper bound")
{
  for (int round = 0; round < 1000; ++round)
  {
    const auto index = random_index(7);
    REQUIRE(index.has_value());
    CHECK(*index < 7);
  }
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("random_index rejects zero")
{
  const auto invalid_argument = std::unexpected(std::errc::invalid_argument);
  CHECK(random_index(0) == invalid_argument);
}

// ---------------------------------------------------------------------------------------------------------------------
