#include <epm/crypto/aead.hpp>
#include <epm/crypto/random.hpp>
#include <epm/crypto/secret_buffer.hpp>

#include <algorithm>
#include <cstddef>
#include <print>
#include <span>
#include <string_view>
#include <system_error>
#include <utility>

using epm::crypto::key_size;
using epm::crypto::open;
using epm::crypto::seal;
using epm::crypto::seal_overhead;
using epm::crypto::SecretBuffer;

// ---------------------------------------------------------------------------------------------------------------------

namespace
{
  auto check(bool condition, const char* name) -> bool
  {
    if (!condition)
    {
      std::println("FAIL: {}", name);
    }
    return condition;
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto as_bytes(std::string_view text) -> std::span<const std::byte>
  {
    return std::as_bytes(std::span{text.data(), text.size()});
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto random_key() -> SecretBuffer
  {
    auto key = SecretBuffer::allocate(key_size);
    (void)epm::crypto::fill_random(key->bytes());
    return std::move(*key);
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto round_trip() -> bool
  {
    const auto key = random_key();
    auto sealed = seal(key.bytes(), as_bytes("my secret"), as_bytes("header"));
    if (!check(sealed.has_value(), "seal succeeds"))
    {
      return false;
    }
    auto plain = open(key.bytes(), *sealed, as_bytes("header"));
    return check(sealed->size() == seal_overhead + 9, "sealed size") && check(plain.has_value(), "open succeeds") &&
           check(std::ranges::equal(plain->bytes(), as_bytes("my secret")), "same plaintext");
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto empty_plaintext_round_trip() -> bool
  {
    const auto key = random_key();
    auto sealed = seal(key.bytes(), {}, {});
    auto plain = sealed ? open(key.bytes(), *sealed, {}) : std::unexpected(sealed.error());
    return check(sealed && sealed->size() == seal_overhead, "empty seal size") &&
           check(plain && plain->empty(), "empty open");
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto same_input_seals_differently() -> bool
  {
    const auto key = random_key();
    auto first = seal(key.bytes(), as_bytes("same"), {});
    auto second = seal(key.bytes(), as_bytes("same"), {});
    return check(first && second && *first != *second, "random nonce makes output differ");
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto rejects_wrong_key_and_tampering() -> bool
  {
    const auto key = random_key();
    const auto other_key = random_key();
    auto sealed = seal(key.bytes(), as_bytes("my secret"), as_bytes("header"));
    if (!check(sealed.has_value(), "seal succeeds"))
    {
      return false;
    }

    auto tampered_body = *sealed;
    tampered_body.back() ^= std::byte{1};
    auto tampered_nonce = *sealed;
    tampered_nonce.front() ^= std::byte{1};

    const auto fails_with = [](const auto& result, std::errc code) -> bool
    {
      return !result && result.error() == code;
    };
    return check(fails_with(open(other_key.bytes(), *sealed, as_bytes("header")), std::errc::bad_message),
                 "wrong key") &&
           check(fails_with(open(key.bytes(), tampered_body, as_bytes("header")), std::errc::bad_message),
                 "changed body") &&
           check(fails_with(open(key.bytes(), tampered_nonce, as_bytes("header")), std::errc::bad_message),
                 "changed nonce") &&
           check(fails_with(open(key.bytes(), *sealed, as_bytes("HEADER")), std::errc::bad_message),
                 "changed header") &&
           check(fails_with(open(key.bytes(), std::span{*sealed}.first(seal_overhead - 1), as_bytes("header")),
                            std::errc::invalid_argument),
                 "too short") &&
           check(fails_with(seal(key.bytes().first(16), as_bytes("x"), {}), std::errc::invalid_argument),
                 "wrong key size");
  }
}

// ---------------------------------------------------------------------------------------------------------------------

auto main() -> int
{
  const bool ok = round_trip() && empty_plaintext_round_trip() && same_input_seals_differently() &&
                  rejects_wrong_key_and_tampering();
  return ok ? 0 : 1;
}

// ---------------------------------------------------------------------------------------------------------------------
