module;

#include <cstddef>
#include <expected>
#include <filesystem>
#include <span>
#include <string_view>
#include <system_error>

export module epm.vault:backup;

// -------------------------------------------------------------------------------------------------

export namespace epm::vault
{
  inline namespace v0
  {
    struct BackupInfo
    {
      std::size_t entries = 0;
      std::filesystem::file_time_type saved{};
    };

    [[nodiscard]] auto backup_path(const std::filesystem::path& vault) -> std::filesystem::path;
    [[nodiscard]] auto inspect_backup(const std::filesystem::path& vault,
                                      std::span<const std::byte> password)
        -> std::expected<BackupInfo, std::errc>;
    [[nodiscard]] auto restore_backup(const std::filesystem::path& vault,
                                      std::span<const std::byte> password, std::string_view stamp)
        -> std::expected<std::filesystem::path, std::errc>;
  }
}

// -------------------------------------------------------------------------------------------------
