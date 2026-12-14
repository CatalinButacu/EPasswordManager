#include <epm/crypto/aead.hpp>
#include <epm/crypto/random.hpp>
#include <epm/crypto/secret_buffer.hpp>

#include <algorithm>
#include <cstddef>
#include <span>
#include <string_view>
#include <system_error>
#include <utility>

#include <catch2/catch_test_macros.hpp>

using epm::crypto::key_size;
using epm::crypto::open;
using epm::crypto::seal;
using epm::crypto::seal_overhead;
using epm::crypto::SecretBuffer;

// ---------------------------------------------------------------------------------------------------------------------

namespace
{
  auto as_bytes(std::string_view text) -> std::span<const std::byte>
  {
    return std::as_bytes(std::span{text.data(), text.size()});
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto random_key() -> SecretBuffer
  {
    auto key = SecretBuffer::allocate(key_size);
    REQUIRE(key.has_value());
    REQUIRE(epm::crypto::fill_random(key->bytes()).has_value());
    return std::move(*key);
  }
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("seal and open round trip")
{
  const auto key = random_key();
  const auto header = as_bytes("header");
  const auto sealed = seal(key.bytes(), as_bytes("my secret"), header);
  REQUIRE(sealed.has_value());
  CHECK(sealed->size() == seal_overhead + 9);

  const auto plain = open(key.bytes(), *sealed, header);
  REQUIRE(plain.has_value());
  CHECK(std::ranges::equal(plain->bytes(), as_bytes("my secret")));
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("empty plaintext round trip")
{
  const auto key = random_key();
  const auto sealed = seal(key.bytes(), {}, {});
  REQUIRE(sealed.has_value());
  CHECK(sealed->size() == seal_overhead);

  const auto plain = open(key.bytes(), *sealed, {});
  REQUIRE(plain.has_value());
  CHECK(plain->empty());
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("same input seals differently")
{
  const auto key = random_key();
  const auto first = seal(key.bytes(), as_bytes("same"), {});
  const auto second = seal(key.bytes(), as_bytes("same"), {});
  REQUIRE(first.has_value());
  REQUIRE(second.has_value());
  CHECK(*first != *second);
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("open rejects wrong key and tampering")
{
  const auto key = random_key();
  const auto other_key = random_key();
  const auto header = as_bytes("header");
  const auto sealed = seal(key.bytes(), as_bytes("my secret"), header);
  REQUIRE(sealed.has_value());

  auto tampered_body = *sealed;
  tampered_body.back() ^= std::byte{1};
  auto tampered_nonce = *sealed;
  tampered_nonce.front() ^= std::byte{1};
  const auto too_short = std::span{*sealed}.first(seal_overhead - 1);
  const auto bad_message = std::unexpected(std::errc::bad_message);
  const auto invalid_argument = std::unexpected(std::errc::invalid_argument);

  CHECK(open(other_key.bytes(), *sealed, header) == bad_message);
  CHECK(open(key.bytes(), tampered_body, header) == bad_message);
  CHECK(open(key.bytes(), tampered_nonce, header) == bad_message);
  CHECK(open(key.bytes(), *sealed, as_bytes("HEADER")) == bad_message);
  CHECK(open(key.bytes(), too_short, header) == invalid_argument);
  CHECK(seal(key.bytes().first(16), as_bytes("x"), {}) == invalid_argument);
}

// ---------------------------------------------------------------------------------------------------------------------
