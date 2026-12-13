#pragma once

#include <epm/crypto/secret_buffer.hpp>

#include <cstddef>
#include <expected>
#include <span>
#include <system_error>
#include <vector>

namespace epm::crypto
{
inline constexpr std::size_t key_size = 32;
inline constexpr std::size_t nonce_size = 24;
inline constexpr std::size_t tag_size = 16;
inline constexpr std::size_t seal_overhead = nonce_size + tag_size;

[[nodiscard]] std::expected<std::vector<std::byte>, std::errc> seal(std::span<const std::byte> key,
                                                                    std::span<const std::byte> plain,
                                                                    std::span<const std::byte> associated) noexcept;

[[nodiscard]] std::expected<SecretBuffer, std::errc> open(std::span<const std::byte> key,
                                                          std::span<const std::byte> sealed,
                                                          std::span<const std::byte> associated) noexcept;
}
