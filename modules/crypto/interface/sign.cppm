// Ed25519 signatures
module;

#include <epm/contracts.hpp>

#include <array>
#include <cstddef>
#include <expected>
#include <span>
#include <system_error>

export module epm.crypto:sign;

import :secret_buffer;

// -------------------------------------------------------------------------------------------------

export namespace epm::crypto
{
  inline namespace v0
  {
    inline constexpr std::size_t sign_public_size = 32;
    inline constexpr std::size_t sign_secret_size = 64;
    inline constexpr std::size_t signature_size = 64;

    struct SignKeys
    {
      SecretBuffer secret;
      std::array<std::byte, sign_public_size> public_key;
    };

    [[nodiscard]] auto make_sign_keys() noexcept -> std::expected<SignKeys, std::errc>;

    [[nodiscard]] auto sign(std::span<const std::byte> secret,
                            std::span<const std::byte> message) noexcept
        -> std::expected<std::array<std::byte, signature_size>, std::errc> EPM_PRE(
            secret.size() == sign_secret_size);

    [[nodiscard]] auto verify(std::span<const std::byte, sign_public_size> public_key,
                              std::span<const std::byte> message,
                              std::span<const std::byte, signature_size> signature) noexcept
        -> bool;
  }
}

// -------------------------------------------------------------------------------------------------
