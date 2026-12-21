// Ed25519 signatures
#include <array>
#include <cstddef>
#include <span>

#include <catch2/catch_test_macros.hpp>

import epm.crypto;

using epm::crypto::make_sign_keys;
using epm::crypto::sign;
using epm::crypto::verify;

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("signing keys have the Ed25519 sizes")
{
  const auto keys = make_sign_keys();
  REQUIRE(keys.has_value());
  CHECK(keys->secret.size() == 64);
  CHECK(keys->public_key.size() == 32);
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("sign and verify reject tampering and other keys")
{
  const auto keys = make_sign_keys();
  REQUIRE(keys.has_value());
  const auto other_keys = make_sign_keys();
  REQUIRE(other_keys.has_value());
  const std::array message{std::byte{1}, std::byte{2}};
  const auto signature = sign(keys->secret.bytes(), message);
  REQUIRE(signature.has_value());
  CHECK(signature->size() == 64);
  CHECK(verify(keys->public_key, message, *signature));

  auto changed_message = message;
  changed_message.front() ^= std::byte{1};
  auto changed_signature = *signature;
  changed_signature.front() ^= std::byte{1};
  CHECK_FALSE(verify(keys->public_key, changed_message, *signature));
  CHECK_FALSE(verify(keys->public_key, message, changed_signature));
  CHECK_FALSE(verify(other_keys->public_key, message, *signature));
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("empty messages can be signed and verified")
{
  const auto keys = make_sign_keys();
  REQUIRE(keys.has_value());
  const auto signature = sign(keys->secret.bytes(), {});
  REQUIRE(signature.has_value());
  CHECK(verify(keys->public_key, {}, *signature));
}

// ---------------------------------------------------------------------------------------------------------------------
