// KDF: Key Derivation Function
module;

#include <epm/contracts.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <stdexcept>
#include <system_error>

export module epm.crypto:kdf;

import :secret_buffer;

// -------------------------------------------------------------------------------------------------

export namespace epm::crypto
{
  inline namespace v0
  {
    inline constexpr std::size_t salt_size = 16;
    inline constexpr std::uint32_t kdf_min_passes = 1;
    inline constexpr std::uint32_t kdf_min_memory_kib = 8;
    inline constexpr std::uint32_t kdf_max_lanes = 16;

    struct KdfCost
    {
      std::uint32_t passes;
      std::uint32_t memory_kib;
      std::uint32_t lanes = 1;
    };

    [[nodiscard]] constexpr auto is_valid(KdfCost cost) noexcept -> bool;
    [[nodiscard]] consteval auto make_kdf_cost(std::uint32_t passes, std::uint32_t memory_kib,
                                              std::uint32_t lanes = 1) -> KdfCost;

    [[nodiscard]] auto derive_key(std::span<const std::byte> password,
                                  std::span<const std::byte, salt_size> salt, KdfCost cost) noexcept
        -> std::expected<SecretBuffer, std::errc> EPM_PRE(is_valid(cost));

    [[nodiscard]] auto derive_subkey(std::span<const std::byte> key,
                                     std::span<const char, 8> context) noexcept
        -> std::expected<SecretBuffer, std::errc>;
  }
}

// -------------------------------------------------------------------------------------------------

constexpr auto epm::crypto::is_valid(KdfCost cost) noexcept -> bool
{
  return cost.passes >= kdf_min_passes && cost.lanes >= 1 && cost.lanes <= kdf_max_lanes &&
         cost.memory_kib >= kdf_min_memory_kib * cost.lanes;
}

// -------------------------------------------------------------------------------------------------

consteval auto epm::crypto::make_kdf_cost(std::uint32_t passes, std::uint32_t memory_kib,
                                         std::uint32_t lanes) -> KdfCost
{
  const KdfCost cost{passes, memory_kib, lanes};
  if (!is_valid(cost))
  {
    throw std::invalid_argument("Invalid Argon2id cost");
  }
  return cost;
}

// -------------------------------------------------------------------------------------------------

export namespace epm::crypto
{
  inline namespace v0
  {
    inline constexpr KdfCost kdf_interactive = make_kdf_cost(2, 64 * 1024);
    inline constexpr KdfCost kdf_moderate = make_kdf_cost(3, 256 * 1024);
    inline constexpr KdfCost kdf_default = make_kdf_cost(12, 64 * 1024, 4);
  }
}

// -------------------------------------------------------------------------------------------------
