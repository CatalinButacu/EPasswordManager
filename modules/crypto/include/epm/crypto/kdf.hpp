#pragma once

#include <epm/crypto/aead.hpp>
#include <epm/crypto/secret_buffer.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <stdexcept>
#include <system_error>

namespace epm::crypto
{
  inline constexpr std::size_t salt_size = 16;
  inline constexpr std::uint32_t kdf_min_passes = 1;
  inline constexpr std::uint32_t kdf_min_memory_kib = 8;

  struct KdfCost
  {
    std::uint32_t passes;
    std::uint32_t memory_kib;
  };

  [[nodiscard]] constexpr auto is_valid(KdfCost cost) noexcept -> bool;
  [[nodiscard]] consteval auto make_kdf_cost(std::uint32_t passes, std::uint32_t memory_kib) -> KdfCost;

  [[nodiscard]] auto derive_key(std::span<const std::byte> password, std::span<const std::byte, salt_size> salt,
                                KdfCost cost) noexcept -> std::expected<SecretBuffer, std::errc>;
}

#include <epm/crypto/kdf.i.hpp>

namespace epm::crypto
{
  inline constexpr KdfCost kdf_interactive = make_kdf_cost(2, 64 * 1024);
  inline constexpr KdfCost kdf_moderate = make_kdf_cost(3, 256 * 1024);
  inline constexpr KdfCost kdf_default = make_kdf_cost(8, 64 * 1024);
}
