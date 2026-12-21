// Signed update manifests
module;

#include <cstddef>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>

export module epm.update:manifest;

import epm.crypto;
import :release;

// ---------------------------------------------------------------------------------------------------------------------

export namespace epm::update
{
  inline namespace v0
  {
    inline constexpr std::string_view product_name = "EPasswordManager";

    struct Manifest
    {
      Version version;
      std::string url;
      std::string sha256;
      std::string notes;
    };

    [[nodiscard]] auto parse_manifest(std::string_view text) -> std::expected<Manifest, std::errc>;

    [[nodiscard]] auto check(std::span<const std::byte> manifest, std::span<const std::byte> signature,
                             std::span<const std::byte, epm::crypto::sign_public_size> public_key, Version current)
        -> std::expected<std::optional<Manifest>, std::errc>;
  }
}

// ---------------------------------------------------------------------------------------------------------------------
