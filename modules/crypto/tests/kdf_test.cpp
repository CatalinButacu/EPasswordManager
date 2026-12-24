// KDF: Key Derivation Function
#include "../source/argon2.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <expected>
#include <span>
#include <string_view>

#include <catch2/catch_test_macros.hpp>

import epm.crypto;

using epm::crypto::derive_key;
using epm::crypto::is_valid;
using epm::crypto::KdfCost;
using epm::crypto::salt_size;
using epm::crypto::SecretBuffer;
using epm::crypto::detail::argon2id;

// -------------------------------------------------------------------------------------------------

static_assert(epm::crypto::is_valid(epm::crypto::kdf_default));
static_assert(!epm::crypto::is_valid(KdfCost{0, 8}));
static_assert(!epm::crypto::is_valid(KdfCost{1, 7}));

// -------------------------------------------------------------------------------------------------

namespace
{
  constexpr KdfCost fast_cost{1, 8};

  auto as_bytes(std::string_view text) -> std::span<const std::byte>
  {
    return std::as_bytes(std::span{text.data(), text.size()});
  }
}

// -------------------------------------------------------------------------------------------------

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

// -------------------------------------------------------------------------------------------------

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

// -------------------------------------------------------------------------------------------------

TEST_CASE("too low cost is rejected")
{
  STATIC_REQUIRE_FALSE(is_valid(KdfCost{0, 8}));
  STATIC_REQUIRE_FALSE(is_valid(KdfCost{1, 7}));
  STATIC_REQUIRE(is_valid(KdfCost{1, 8}));
  STATIC_REQUIRE_FALSE(is_valid(KdfCost{1, 31, 4}));
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("OpenSSL and libsodium agree for one Argon2id lane")
{
  const std::array<std::byte, salt_size> salt{std::byte{1}};
  const auto password = as_bytes("correct horse");
  const auto sodium = derive_key(password, salt, {2, 32});
  auto openssl = SecretBuffer::allocate(epm::crypto::key_size);
  REQUIRE(sodium.has_value());
  REQUIRE(openssl.has_value());

  const auto derived = argon2id(openssl->bytes(), password, salt, {2, 32, 1, 1});
  REQUIRE(derived.has_value());
  CHECK(std::ranges::equal(openssl->bytes(), sodium->bytes()));
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("four Argon2id lanes produce the regression key regardless of thread count")
{
  const std::array<std::byte, salt_size> salt{std::byte{1}};
  const auto password = as_bytes("correct horse");
  const auto automatic = derive_key(password, salt, {3, 32, 4});
  auto serial = SecretBuffer::allocate(epm::crypto::key_size);
  auto parallel = SecretBuffer::allocate(epm::crypto::key_size);
  REQUIRE(automatic.has_value());
  REQUIRE(serial.has_value());
  REQUIRE(parallel.has_value());

  const auto one_thread = argon2id(serial->bytes(), password, salt, {3, 32, 4, 1});
  const auto four_threads = argon2id(parallel->bytes(), password, salt, {3, 32, 4, 4});
  REQUIRE(one_thread.has_value());
  REQUIRE(four_threads.has_value());
  CHECK(std::ranges::equal(serial->bytes(), parallel->bytes()));
  CHECK(std::ranges::equal(serial->bytes(), automatic->bytes()));

  CHECK(epm::crypto::to_hex(serial->bytes()) ==
        "5ab4ef0ea3454a7929b340972b783b0d2de06a49cb09ca6b15d72e9836869610");
}

// -------------------------------------------------------------------------------------------------
