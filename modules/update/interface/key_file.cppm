// Password-protected update signing keys
module;

#include <epm/contracts.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <system_error>
#include <vector>

export module epm.update:key_file;

import epm.crypto;

// ---------------------------------------------------------------------------------------------------------------------

export namespace epm::update
{
  inline namespace v0
  {
    inline constexpr std::array<std::byte, 4> key_file_magic{std::byte{'E'}, std::byte{'P'}, std::byte{'M'},
                                                             std::byte{'K'}};
    inline constexpr std::uint8_t key_file_format = 1;

    [[nodiscard]] auto seal_key_file(std::span<const std::byte> secret, std::span<const std::byte> password,
                                     epm::crypto::KdfCost cost)
        -> std::expected<std::vector<std::byte>, std::errc> EPM_PRE(secret.size() == epm::crypto::sign_secret_size)
            EPM_PRE(epm::crypto::is_valid(cost));

    [[nodiscard]] auto open_key_file(std::span<const std::byte> bytes, std::span<const std::byte> password)
        -> std::expected<epm::crypto::SecretBuffer, std::errc>;
  }
}

// ---------------------------------------------------------------------------------------------------------------------
