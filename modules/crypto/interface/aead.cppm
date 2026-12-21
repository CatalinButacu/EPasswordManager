// AEAD: Authenticated Encryption with Associated Data
module;

#include <epm/contracts.hpp>

#include <cstddef>
#include <expected>
#include <span>
#include <system_error>
#include <vector>

export module epm.crypto:aead;

import :secret_buffer;

// ---------------------------------------------------------------------------------------------------------------------

export namespace epm::crypto
{
  inline namespace v0
  {
    inline constexpr std::size_t key_size = 32;
    inline constexpr std::size_t nonce_size = 24;
    inline constexpr std::size_t tag_size = 16;
    inline constexpr std::size_t seal_overhead = nonce_size + tag_size;

    [[nodiscard]] auto seal(std::span<const std::byte> key, std::span<const std::byte> plain,
                            std::span<const std::byte> associated) noexcept
        -> std::expected<std::vector<std::byte>, std::errc> EPM_PRE(key.size() == key_size);

    [[nodiscard]] auto open(std::span<const std::byte> key, std::span<const std::byte> sealed,
                            std::span<const std::byte> associated) noexcept
        -> std::expected<SecretBuffer, std::errc> EPM_PRE(key.size() == key_size);
  }
}

// ---------------------------------------------------------------------------------------------------------------------
