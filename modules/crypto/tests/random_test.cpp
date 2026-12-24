#include <algorithm>
#include <array>
#include <cstddef>
#include <span>

#include <catch2/catch_test_macros.hpp>

import epm.crypto;

using epm::crypto::fill_random;
using epm::crypto::random_index;

// -------------------------------------------------------------------------------------------------

TEST_CASE("fill_random gives different values")
{
  std::array<std::byte, 32> first{};
  std::array<std::byte, 32> second{};
  const auto filled_first = fill_random(first);
  REQUIRE(filled_first.has_value());
  const auto filled_second = fill_random(second);
  REQUIRE(filled_second.has_value());

  const auto is_set = [](std::byte b) -> bool
  {
    return b != std::byte{0};
  };
  CHECK(std::ranges::any_of(first, is_set));
  CHECK(first != second);
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("fill_random accepts empty output")
{
  const auto filled = fill_random(std::span<std::byte>{});
  CHECK(filled.has_value());
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("random_index stays below the upper bound")
{
  for (int round = 0; round < 1000; ++round)
  {
    const auto index = random_index(7);
    REQUIRE(index.has_value());
    CHECK(*index < 7);
  }
}

// -------------------------------------------------------------------------------------------------
