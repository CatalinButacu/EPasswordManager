// Password-protected update signing keys
module;

#include <epm/contracts.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <system_error>
#include <vector>

module epm.update;

import epm.crypto;

using epm::crypto::KdfCost;
using epm::crypto::SecretBuffer;
using epm::update::key_file_format;
using epm::update::key_file_magic;

// -------------------------------------------------------------------------------------------------

namespace
{
  constexpr auto magic_size = key_file_magic.size();
  constexpr std::size_t header_size = magic_size + sizeof(key_file_format) +
                                      2 * sizeof(std::uint32_t) + epm::crypto::salt_size;
  constexpr std::size_t file_size =
      header_size + epm::crypto::seal_overhead + epm::crypto::sign_secret_size;
  using Salt = std::span<const std::byte, epm::crypto::salt_size>;

  // -----------------------------------------------------------------------------------------------

  auto put(std::vector<std::byte>& out, std::uint32_t value) -> void
  {
    if constexpr (std::endian::native == std::endian::big)
    {
      value = std::byteswap(value);
    }
    const auto bytes = std::bit_cast<std::array<std::byte, sizeof(value)>>(value);
    const auto end = out.end();
    const auto first = bytes.begin();
    const auto last = bytes.end();
    out.insert(end, first, last);
  }

  // -----------------------------------------------------------------------------------------------

  auto header_bytes(KdfCost cost, Salt salt) -> std::vector<std::byte>
  {
    const auto magic_first = key_file_magic.begin();
    const auto magic_last = key_file_magic.end();
    std::vector<std::byte> out{magic_first, magic_last};
    out.reserve(file_size);
    out.push_back(std::byte{key_file_format});
    put(out, cost.passes);
    put(out, cost.memory_kib);

    const auto end = out.end();
    const auto salt_first = salt.begin();
    const auto salt_last = salt.end();
    out.insert(end, salt_first, salt_last);
    return out;
  }

  // -----------------------------------------------------------------------------------------------

  class Reader
  {
  public:
    explicit Reader(std::span<const std::byte, header_size> data) noexcept : data_{data}
    {
    }

    // ---------------------------------------------------------------------------------------------

    template <std::size_t Count>
    auto take() noexcept -> std::span<const std::byte, Count>
    {
      const auto part = data_.subspan(offset_, Count);
      offset_ += Count;
      return part.template first<Count>();
    }

    // ---------------------------------------------------------------------------------------------

    template <typename T>
    auto get() noexcept -> T
    {
      const auto raw = take<sizeof(T)>();
      std::array<std::byte, sizeof(T)> bytes{};
      const auto first = bytes.begin();
      std::ranges::copy(raw, first);
      auto value = std::bit_cast<T>(bytes);
      if constexpr (std::endian::native == std::endian::big)
      {
        value = std::byteswap(value);
      }
      return value;
    }

  private:
    std::span<const std::byte, header_size> data_;
    std::size_t offset_ = 0;
  };

  // -----------------------------------------------------------------------------------------------

  struct KeyHeader
  {
    KdfCost cost;
    Salt salt;
  };

  auto read_header(std::span<const std::byte, header_size> header)
      -> std::expected<KeyHeader, std::errc>
  {
    const auto bad_message = std::unexpected(std::errc::bad_message);
    Reader reader{header};
    const auto magic = reader.take<magic_size>();
    const auto format = reader.get<std::uint8_t>();
    const auto passes = reader.get<std::uint32_t>();
    const auto memory_kib = reader.get<std::uint32_t>();
    const auto salt = reader.take<epm::crypto::salt_size>();
    const auto magic_matches = std::ranges::equal(magic, key_file_magic);

    if (!magic_matches || format != key_file_format)
    {
      return bad_message;
    }

    const KdfCost cost{passes, memory_kib};
    if (!epm::crypto::is_valid(cost))
    {
      return bad_message;
    }
    return KeyHeader{cost, salt};
  }
}

// -------------------------------------------------------------------------------------------------

auto epm::update::seal_key_file(std::span<const std::byte> secret,
                                std::span<const std::byte> password, KdfCost cost)
    -> std::expected<std::vector<std::byte>, std::errc>
{
  EPM_ASSERT(secret.size() == epm::crypto::sign_secret_size);
  EPM_ASSERT(epm::crypto::is_valid(cost));
  if (cost.lanes != 1)
  {
    return std::unexpected(std::errc::invalid_argument);
  }

  std::array<std::byte, epm::crypto::salt_size> salt{};
  const auto filled = epm::crypto::fill_random(salt);
  if (!filled)
  {
    return std::unexpected(filled.error());
  }

  const auto key = epm::crypto::derive_key(password, salt, cost);
  if (!key)
  {
    return std::unexpected(key.error());
  }

  auto out = header_bytes(cost, salt);
  const auto key_bytes = key->bytes();
  const auto sealed = epm::crypto::seal(key_bytes, secret, out);
  if (!sealed)
  {
    return std::unexpected(sealed.error());
  }

  const auto end = out.end();
  const auto first = sealed->begin();
  const auto last = sealed->end();
  out.insert(end, first, last);
  return out;
}

// -------------------------------------------------------------------------------------------------

auto epm::update::open_key_file(std::span<const std::byte> bytes,
                                std::span<const std::byte> password)
    -> std::expected<SecretBuffer, std::errc>
{
  const auto bad_message = std::unexpected(std::errc::bad_message);
  if (bytes.size() != file_size)
  {
    return bad_message;
  }

  const auto header = bytes.first<header_size>();
  const auto parsed = read_header(header);
  if (!parsed)
  {
    return std::unexpected(parsed.error());
  }

  const auto key = epm::crypto::derive_key(password, parsed->salt, parsed->cost);
  if (!key)
  {
    return std::unexpected(key.error());
  }

  const auto key_bytes = key->bytes();
  const auto sealed = bytes.subspan(header_size);
  auto secret = epm::crypto::open(key_bytes, sealed, header);
  if (!secret || secret->size() != epm::crypto::sign_secret_size)
  {
    return bad_message;
  }
  return secret;
}

// -------------------------------------------------------------------------------------------------
