module;

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>

#include <openssl/hmac.h>

module epm.sync;

import epm.crypto;

// -------------------------------------------------------------------------------------------------

namespace
{
  constexpr std::string_view base32 = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";
  constexpr std::size_t random_size = 16;
  constexpr std::size_t pairing_size = (random_size * 8 + 4) / 5;

  using SyncTextResult = std::expected<std::string, std::errc>;
  using TotpCounter = std::array<unsigned char, 8>;

  auto totp_counter(std::uint64_t step) -> TotpCounter
  {
    TotpCounter counter{};
    const auto end = counter.rend();
    for (auto it = counter.rbegin(); it != end; ++it)
    {
      *it = static_cast<unsigned char>(step & 0xffu);
      step >>= 8;
    }
    return counter;
  }
}

// -------------------------------------------------------------------------------------------------

auto epm::sync::signing_message(std::string_view method, std::string_view path, std::int64_t time,
                                std::span<const std::byte> body) -> std::string
{
  std::string message(signing_label);
  message.append("\n");
  message.append(method);
  message.append("\n");
  message.append(path);

  message.append("\n");
  message.append(std::to_string(time));
  message.append("\n");
  message.append(crypto::to_hex(crypto::sha256(body)));
  return message;
}

// -------------------------------------------------------------------------------------------------

auto epm::sync::sign_request(std::span<const std::byte> secret_key, std::string_view method,
                             std::string_view path, std::int64_t time,
                             std::span<const std::byte> body) -> SyncTextResult
{
  if (secret_key.size() != crypto::sign_secret_size)
  {
    return std::unexpected(std::errc::invalid_argument);
  }

  const auto message = signing_message(method, path, time, body);
  const auto signature = crypto::sign(secret_key, std::as_bytes(std::span(message)));
  if (!signature)
  {
    return std::unexpected(signature.error());
  }
  return crypto::to_base64(*signature);
}

// -------------------------------------------------------------------------------------------------

auto epm::sync::verify_request(std::span<const std::byte, 32> public_key, std::string_view method,
                               std::string_view path, std::int64_t time,
                               std::span<const std::byte> body, std::string_view signature_base64)
    -> bool
{
  if (signature_base64.size() != (crypto::signature_size + 2) / 3 * 4)
  {
    return false;
  }

  const auto signature = crypto::from_base64(signature_base64);
  if (!signature || signature->size() != crypto::signature_size)
  {
    return false;
  }

  const auto message = signing_message(method, path, time, body);
  return crypto::verify(public_key, std::as_bytes(std::span(message)),
                        std::span<const std::byte, crypto::signature_size>(*signature));
}

// -------------------------------------------------------------------------------------------------

auto epm::sync::make_id() -> SyncTextResult
{
  std::array<std::byte, random_size> data;
  if (const auto result = crypto::fill_random(data); !result)
  {
    return std::unexpected(result.error());
  }
  return crypto::to_hex(data);
}

// -------------------------------------------------------------------------------------------------

auto epm::sync::make_pairing_code() -> SyncTextResult
{
  std::array<std::byte, random_size> data;
  if (const auto result = crypto::fill_random(data); !result)
  {
    return std::unexpected(result.error());
  }

  const auto encoded = base32_encode(data);
  std::string code;
  code.reserve(pairing_size + (pairing_size - 1) / 4);
  for (const auto ch : encoded)
  {
    if (code.size() % 5 == 4)
    {
      code.push_back('-');
    }
    code.push_back(ch);
  }
  return code;
}

// -------------------------------------------------------------------------------------------------

auto epm::sync::base32_encode(std::span<const std::byte> data) -> std::string
{
  std::string code;
  std::uint32_t buffer = 0;
  int bits = 0;

  for (const auto byte : data)
  {
    buffer = (buffer << 8) | std::to_integer<std::uint32_t>(byte);
    bits += 8;
    while (bits >= 5)
    {
      bits -= 5;
      code.push_back(base32[(buffer >> bits) & 31u]);
    }
  }

  if (bits != 0)
  {
    code.push_back(base32[(buffer << (5 - bits)) & 31u]);
  }
  return code;
}

// -------------------------------------------------------------------------------------------------

auto epm::sync::totp_code(const TotpSecret& secret, std::uint64_t step) -> std::string
{
  const auto counter = totp_counter(step);
  std::array<unsigned char, EVP_MAX_MD_SIZE> digest{};
  unsigned int size = 0;
  if (!HMAC(EVP_sha1(), secret.data(), static_cast<int>(secret.size()), counter.data(),
            counter.size(), digest.data(), &size) || size != 20)
  {
    throw std::runtime_error("Could not calculate TOTP");
  }

  const auto offset = digest[size - 1] & 15u;
  std::uint32_t value = digest[offset] & 127u;
  for (std::size_t i = 1; i < 4; ++i)
  {
    value = (value << 8) | digest[offset + i];
  }

  auto code = std::to_string(value % 1000000u);
  code.insert(0, 6 - code.size(), '0');
  return code;
}

// -------------------------------------------------------------------------------------------------

auto epm::sync::normalize_pairing_code(std::string_view text) -> std::optional<std::string>
{
  std::string code;
  code.reserve(pairing_size);
  for (auto ch : text)
  {
    if (ch == '-' || ch == ' ')
    {
      continue;
    }

    if (ch >= 'a' && ch <= 'z')
    {
      ch = static_cast<char>(ch - 'a' + 'A');
    }
    const auto length = code.size();
    if (length == pairing_size || base32.find(ch) == std::string_view::npos)
    {
      return std::nullopt;
    }
    code.push_back(ch);
  }

  if (code.size() != pairing_size)
  {
    return std::nullopt;
  }
  return code;
}

// -------------------------------------------------------------------------------------------------
