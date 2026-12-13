#pragma once

#include <epm/crypto/aead.hpp>
#include <epm/crypto/secret_buffer.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <system_error>

namespace epm::crypto
{
inline constexpr std::size_t salt_size = 16;

struct KdfCost
{
  std::uint32_t passes;
  std::uint32_t memory_kib;
};

inline constexpr KdfCost kdf_interactive{2, 64 * 1024};
inline constexpr KdfCost kdf_moderate{3, 256 * 1024};
inline constexpr KdfCost kdf_default{8, 64 * 1024};

[[nodiscard]] std::expected<SecretBuffer, std::errc> derive_key(std::span<const std::byte> password,
                                                                std::span<const std::byte, salt_size> salt,
                                                                KdfCost cost) noexcept;
}
