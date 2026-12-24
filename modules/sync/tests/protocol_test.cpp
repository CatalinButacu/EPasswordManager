#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <system_error>

#include <catch2/catch_test_macros.hpp>

import epm.crypto;
import epm.sync;

using epm::sync::make_id;
using epm::sync::make_pairing_code;
using epm::sync::normalize_pairing_code;
using epm::sync::sign_request;
using epm::sync::signing_message;
using epm::sync::verify_request;

// -------------------------------------------------------------------------------------------------

TEST_CASE("request signing message includes the body digest and decimal time")
{
  constexpr std::string_view body = "abc";
  CHECK(signing_message("PUT", "/v1/vault", 1700000000, std::as_bytes(std::span(body))) ==
        "EPM-SYNC-1\nPUT\n/v1/vault\n1700000000\n"
        "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("request signatures verify only for the original request")
{
  const auto keys = epm::crypto::make_sign_keys();
  REQUIRE(keys.has_value());

  constexpr auto method = "PUT";
  constexpr auto path = "/v1/vault";
  constexpr auto time = 1700000000;
  constexpr std::array body{std::byte{0x00}, std::byte{0xff}};
  const auto signature = sign_request(keys->secret.bytes(), method, path, time, body);
  REQUIRE(signature.has_value());
  REQUIRE_FALSE(signature->empty());

  const auto& public_key = keys->public_key;
  auto changed_body = body;
  changed_body.front() ^= std::byte{1};
  auto changed_signature = *signature;
  auto& first_character = changed_signature.front();
  first_character = first_character == 'A' ? 'B' : 'A';

  CHECK(verify_request(public_key, method, path, time, body, *signature));
  CHECK_FALSE(verify_request(public_key, "POST", path, time, body, *signature));
  CHECK_FALSE(verify_request(public_key, method, "/v1/devices", time, body, *signature));
  CHECK_FALSE(verify_request(public_key, method, path, time + 1, body, *signature));
  CHECK_FALSE(verify_request(public_key, method, path, time, changed_body, *signature));
  CHECK_FALSE(verify_request(public_key, method, path, time, body, changed_signature));

  changed_signature.front() = '@';
  CHECK_FALSE(verify_request(public_key, method, path, time, body, changed_signature));
  const std::array<std::byte, 65> oversized_signature{};
  const auto oversized = epm::crypto::to_base64(oversized_signature);
  CHECK_FALSE(verify_request(public_key, method, path, time, body, oversized));

  const auto bad_key = sign_request({}, method, path, time, body);
  REQUIRE_FALSE(bad_key.has_value());
  CHECK(bad_key.error() == std::errc::invalid_argument);
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("sync IDs are random 32-character lowercase hex strings")
{
  const auto first = make_id();
  const auto second = make_id();
  REQUIRE(first.has_value());
  REQUIRE(second.has_value());
  CHECK(first->size() == 32);
  CHECK(first->find_first_not_of("0123456789abcdef") == std::string_view::npos);
  CHECK(*first != *second);
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("pairing codes use unpadded RFC 4648 base32 in groups of four")
{
  const auto code = make_pairing_code();
  REQUIRE(code.has_value());
  REQUIRE(code->size() == 32);

  constexpr std::string_view alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";
  for (std::size_t i = 0; i < code->size(); ++i)
  {
    if (i % 5 == 4)
    {
      CHECK((*code)[i] == '-');
    }
    else
    {
      CHECK(alphabet.find((*code)[i]) != std::string_view::npos);
    }
  }

  constexpr std::string_view final_characters = "AEIMQUY4";
  CHECK(final_characters.find(code->back()) != std::string_view::npos);
  const auto normalized = normalize_pairing_code(*code);
  CHECK(normalized.has_value());
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("pairing codes normalize case and separators but reject invalid input")
{
  const auto normalized = normalize_pairing_code("abcd efgh-ijkl mnop qrst uvwx yz");
  REQUIRE(normalized.has_value());
  CHECK(*normalized == "ABCDEFGHIJKLMNOPQRSTUVWXYZ");
  const auto too_short = normalize_pairing_code("ABCDEFGHIJKLMNOPQRSTUVWXY");
  CHECK_FALSE(too_short.has_value());
  const auto invalid_character = normalize_pairing_code("1BCDEFGHIJKLMNOPQRSTUVWXYZ");
  CHECK_FALSE(invalid_character.has_value());
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("TOTP matches the last six digits of the RFC 6238 SHA-1 vectors")
{
  constexpr std::string_view key = "12345678901234567890";
  epm::sync::TotpSecret secret{};
  for (std::size_t i = 0; i < secret.size(); ++i)
  {
    secret[i] = static_cast<std::byte>(key[i]);
  }

  CHECK(epm::sync::base32_encode(secret) == "GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQ");
  CHECK(epm::sync::totp_code(secret, 59 / 30) == "287082");
  CHECK(epm::sync::totp_code(secret, 1111111109 / 30) == "081804");
  CHECK(epm::sync::totp_code(secret, 1111111111 / 30) == "050471");
  CHECK(epm::sync::totp_code(secret, 1234567890 / 30) == "005924");
  CHECK(epm::sync::totp_code(secret, 2000000000 / 30) == "279037");
  CHECK(epm::sync::totp_code(secret, 20000000000ull / 30) == "353130");
}
