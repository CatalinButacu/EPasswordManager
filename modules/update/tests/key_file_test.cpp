// Password-protected update signing keys
#include <algorithm>
#include <array>
#include <cstddef>
#include <expected>
#include <span>
#include <string_view>
#include <system_error>

#include <catch2/catch_test_macros.hpp>

import epm.crypto;
import epm.update;

using epm::crypto::make_sign_keys;
using epm::crypto::sign;
using epm::crypto::verify;
using epm::update::open_key_file;
using epm::update::seal_key_file;

// -------------------------------------------------------------------------------------------------

namespace
{
  auto as_bytes(std::string_view text) noexcept -> std::span<const std::byte>
  {
    const auto* data = text.data();
    const auto size = text.size();
    return std::as_bytes(std::span{data, size});
  }
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("a protected signing key round trips and still signs")
{
  const auto keys = make_sign_keys();
  REQUIRE(keys.has_value());
  const auto original = keys->secret.bytes();
  const auto password = as_bytes("signing password");
  const auto sealed = seal_key_file(original, password, {1, 8});
  REQUIRE(sealed.has_value());

  constexpr std::array prefix{std::byte{'E'}, std::byte{'P'}, std::byte{'M'}, std::byte{'K'},
                              std::byte{1},   std::byte{1},   std::byte{0},   std::byte{0},
                              std::byte{0},   std::byte{8},   std::byte{0},   std::byte{0},
                              std::byte{0}};
  constexpr auto prefix_size = prefix.size();
  constexpr auto header_size = prefix_size + epm::crypto::salt_size;

  const std::span file{*sealed};
  REQUIRE(file.size() == header_size + epm::crypto::sign_secret_size + epm::crypto::seal_overhead);
  const auto file_prefix = file.first<prefix_size>();
  CHECK(std::ranges::equal(file_prefix, prefix));

  const auto salt = file.subspan<prefix_size, epm::crypto::salt_size>();
  const auto key = epm::crypto::derive_key(password, salt, {1, 8});
  REQUIRE(key.has_value());
  const auto key_bytes = key->bytes();
  const auto header = file.first<header_size>();
  const auto payload = file.subspan(header_size);
  const auto authenticated = epm::crypto::open(key_bytes, payload, header);
  REQUIRE(authenticated.has_value());

  const auto opened = open_key_file(*sealed, password);
  REQUIRE(opened.has_value());
  const auto secret = opened->bytes();
  CHECK(std::ranges::equal(secret, original));

  const auto message = as_bytes("update manifest");
  const auto signature = sign(secret, message);
  REQUIRE(signature.has_value());
  CHECK(verify(keys->public_key, message, *signature));
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("a key file cannot be written with a lane count it cannot store")
{
  const auto keys = make_sign_keys();
  REQUIRE(keys.has_value());
  const auto secret = keys->secret.bytes();
  const auto sealed = seal_key_file(secret, as_bytes("signing password"), {1, 32, 4});
  CHECK(sealed == std::unexpected(std::errc::invalid_argument));
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("key files reject the wrong password and malformed data")
{
  const auto keys = make_sign_keys();
  REQUIRE(keys.has_value());
  const auto secret = keys->secret.bytes();
  const auto password = as_bytes("signing password");
  auto sealed = seal_key_file(secret, password, {1, 8});
  REQUIRE(sealed.has_value());
  const auto bad_message = std::unexpected(std::errc::bad_message);

  SECTION("wrong password")
  {
    const auto wrong = as_bytes("another password");
    CHECK(open_key_file(*sealed, wrong) == bad_message);
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("changed header")
  {
    (*sealed)[13] ^= std::byte{1};
    CHECK(open_key_file(*sealed, password) == bad_message);
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("changed sealed key")
  {
    sealed->back() ^= std::byte{1};
    CHECK(open_key_file(*sealed, password) == bad_message);
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("truncated file")
  {
    sealed->pop_back();
    CHECK(open_key_file(*sealed, password) == bad_message);
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("wrong magic")
  {
    sealed->front() ^= std::byte{1};
    CHECK(open_key_file(*sealed, password) == bad_message);
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("unknown format")
  {
    (*sealed)[4] = std::byte{2};
    CHECK(open_key_file(*sealed, password) == bad_message);
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("zero passes")
  {
    (*sealed)[5] = std::byte{0};
    CHECK(open_key_file(*sealed, password) == bad_message);
  }
}

// -------------------------------------------------------------------------------------------------
