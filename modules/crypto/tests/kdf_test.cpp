// KDF: Key Derivation Function
#include <algorithm>
#include <array>
#include <cstddef>
#include <expected>
#include <span>
#include <string_view>
#include <system_error>

#include <catch2/catch_test_macros.hpp>

import epm.crypto;

using epm::crypto::derive_key;
using epm::crypto::KdfCost;
using epm::crypto::salt_size;

// ---------------------------------------------------------------------------------------------------------------------

static_assert(epm::crypto::is_valid(epm::crypto::kdf_default));
static_assert(!epm::crypto::is_valid(KdfCost{0, 8}));
static_assert(!epm::crypto::is_valid(KdfCost{1, 7}));

// ---------------------------------------------------------------------------------------------------------------------

namespace
{
  constexpr KdfCost fast_cost{1, 8};

  auto as_bytes(std::string_view text) -> std::span<const std::byte>
  {
    return std::as_bytes(std::span{text.data(), text.size()});
  }
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("same input gives same key")
{
  const std::array<std::byte, salt_size> salt{std::byte{1}};
  const auto first = derive_key(as_bytes("correct horse"), salt, fast_cost);
  const auto second = derive_key(as_bytes("correct horse"), salt, fast_cost);
  REQUIRE(first.has_value());
  REQUIRE(second.has_value());
  CHECK(first->size() == epm::crypto::key_size);
  CHECK(std::ranges::equal(first->bytes(), second->bytes()));
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("different input gives different key")
{
  const std::array<std::byte, salt_size> salt_a{std::byte{1}};
  const std::array<std::byte, salt_size> salt_b{std::byte{2}};
  const auto base = derive_key(as_bytes("correct horse"), salt_a, fast_cost);
  const auto other_salt = derive_key(as_bytes("correct horse"), salt_b, fast_cost);
  const auto other_password = derive_key(as_bytes("correct horsf"), salt_a, fast_cost);
  REQUIRE(base.has_value());
  REQUIRE(other_salt.has_value());
  REQUIRE(other_password.has_value());
  CHECK_FALSE(std::ranges::equal(base->bytes(), other_salt->bytes()));
  CHECK_FALSE(std::ranges::equal(base->bytes(), other_password->bytes()));
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("too low cost is rejected")
{
  const std::array<std::byte, salt_size> salt{};
  const auto invalid_argument = std::unexpected(std::errc::invalid_argument);
  CHECK(derive_key(as_bytes("x"), salt, KdfCost{0, 8}) == invalid_argument);
}

// ---------------------------------------------------------------------------------------------------------------------
