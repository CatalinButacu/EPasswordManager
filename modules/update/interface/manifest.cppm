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

// -------------------------------------------------------------------------------------------------

export namespace epm::update
{
  inline namespace v0
  {
    inline constexpr std::string_view product_name = "EPasswordManager";

    enum class Platform
    {
      windows,
      android
    };

    struct Package
    {
      std::string url;
      std::string sha256;
      std::size_t size;
    };

    struct Manifest
    {
      Version version;
      std::optional<Package> windows;
      std::optional<Package> android;
      std::string notes;
    };

    struct Update
    {
      Version version;
      std::string url;
      std::string sha256;
      std::size_t size;
      std::string notes;
    };

    [[nodiscard]] auto parse_manifest(std::string_view text, bool allow_loopback = false)
        -> std::expected<Manifest, std::errc>;

    [[nodiscard]] auto check(std::span<const std::byte> manifest,
                             std::span<const std::byte> signature,
                             std::span<const std::byte, epm::crypto::sign_public_size> public_key,
                             Version current,
                             Platform platform, bool allow_loopback = false)
        -> std::expected<std::optional<Update>, std::errc>;
  }
}

// -------------------------------------------------------------------------------------------------
