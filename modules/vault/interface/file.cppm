module;

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <span>
#include <system_error>
#include <vector>

export module epm.vault:file;

import epm.crypto;
import :store;

// -------------------------------------------------------------------------------------------------

export namespace epm::vault
{
  inline namespace v0
  {
    inline constexpr std::array<std::byte, 4> file_magic{
      std::byte{'E'}, std::byte{'P'}, std::byte{'M'}, std::byte{'V'}};
    inline constexpr std::uint16_t legacy_file_format = 1;
    inline constexpr std::uint16_t file_format = 2;
    inline constexpr std::size_t legacy_header_size =
        file_magic.size() + 2 + 4 + 4 + epm::crypto::salt_size;
    inline constexpr std::size_t header_size = legacy_header_size + 4;
    inline constexpr std::uint32_t max_kdf_passes = 32;
    inline constexpr std::uint32_t max_kdf_memory_kib = 1024 * 1024;

    class VaultFile
    {
    public:
      [[nodiscard]] static auto create(std::filesystem::path path,
                                       std::span<const std::byte> password,
                                       epm::crypto::KdfCost cost = epm::crypto::kdf_default)
          -> std::expected<VaultFile, std::errc>;
      [[nodiscard]] static auto open(std::filesystem::path path,
                                     std::span<const std::byte> password)
          -> std::expected<VaultFile, std::errc>;
      [[nodiscard]] static auto open_blob(std::filesystem::path path,
                                          std::span<const std::byte> password,
                                          std::span<const std::byte> blob)
          -> std::expected<VaultFile, std::errc>;

      [[nodiscard]] auto save(Vault next) -> std::expected<void, std::errc>;
      [[nodiscard]] auto vault() const noexcept -> const Vault&;
      [[nodiscard]] auto encrypted_blob(const Vault& vault) const
          -> std::expected<std::vector<std::byte>, std::errc>;
      [[nodiscard]] auto decrypt_blob(std::span<const std::byte> blob) const
          -> std::expected<Vault, std::errc>;
      [[nodiscard]] auto derive_subkey(std::span<const char, 8> context) const
          -> std::expected<epm::crypto::SecretBuffer, std::errc>;

    private:
      VaultFile() = default;

      std::filesystem::path path_;
      std::uint16_t format_ = file_format;
      epm::crypto::KdfCost cost_{};
      std::array<std::byte, epm::crypto::salt_size> salt_{};
      epm::crypto::SecretBuffer key_;
      Vault vault_;
    };
  }
}

// -------------------------------------------------------------------------------------------------
