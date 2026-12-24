module;

#include <sodium.h>

#include <array>
#include <cstddef>
#include <span>

module epm.crypto;

static_assert(epm::crypto::sha256_size == crypto_hash_sha256_BYTES);

// ---------------------------------------------------------------------------------------------------------------------

auto epm::crypto::sha256(std::span<const std::byte> data) noexcept -> std::array<std::byte, sha256_size>
{
  static constexpr unsigned char empty = 0;
  const auto* input = data.empty() ? &empty : reinterpret_cast<const unsigned char*>(data.data());
  std::array<std::byte, sha256_size> hash;
  crypto_hash_sha256(reinterpret_cast<unsigned char*>(hash.data()), input, data.size());
  return hash;
}

// ---------------------------------------------------------------------------------------------------------------------
