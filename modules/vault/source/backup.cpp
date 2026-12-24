module;

#include <cstddef>
#include <expected>
#include <filesystem>
#include <span>
#include <string_view>
#include <system_error>
#include <utility>

module epm.vault;

// -------------------------------------------------------------------------------------------------

namespace
{
  using BackupPathResult = std::expected<std::filesystem::path, std::errc>;

  auto file_error(const std::error_code& error) -> std::errc
  {
    const auto condition = error.default_error_condition();
    const auto& category = condition.category();
    const auto& generic_category = std::generic_category();
    return category == generic_category ? static_cast<std::errc>(condition.value())
                                        : std::errc::io_error;
  }

  // -----------------------------------------------------------------------------------------------

  auto path_status(const std::filesystem::path& path)
      -> std::expected<std::filesystem::file_status, std::errc>
  {
    std::error_code error;
    const auto status = std::filesystem::symlink_status(path, error);
    if (error && error != std::errc::no_such_file_or_directory)
    {
      return std::unexpected(file_error(error));
    }
    return status;
  }

  // -----------------------------------------------------------------------------------------------

  auto move_aside(const std::filesystem::path& vault, std::string_view stamp) -> BackupPathResult
  {
    auto replaced = vault;
    replaced += ".replaced-";
    replaced += stamp;

    const auto status = path_status(replaced);
    if (!status)
    {
      return std::unexpected(status.error());
    }
    if (std::filesystem::exists(*status))
    {
      return std::unexpected(std::errc::file_exists);
    }

    std::error_code error;
    std::filesystem::rename(vault, replaced, error);
    if (error)
    {
      return std::unexpected(file_error(error));
    }
    return replaced;
  }

  // -----------------------------------------------------------------------------------------------

  auto copy_backup(const std::filesystem::path& backup, const std::filesystem::path& vault,
                   const std::filesystem::path& replaced, std::span<const std::byte> password)
      -> std::expected<void, std::errc>
  {
    std::error_code error;
    const auto copied = std::filesystem::copy_file(backup, vault, error);
    if (!copied)
    {
      if (!replaced.empty())
      {
        std::error_code ignored;
        std::filesystem::rename(replaced, vault, ignored);
      }
      return std::unexpected(error ? file_error(error) : std::errc::io_error);
    }

    if (const auto restored = epm::vault::VaultFile::open(vault, password); !restored)
    {
      if (replaced.empty())
      {
        std::filesystem::remove(vault, error);
      }
      else
      {
        std::filesystem::rename(replaced, vault, error);
      }
      return std::unexpected(restored.error());
    }
    return {};
  }
}

// -------------------------------------------------------------------------------------------------

auto epm::vault::backup_path(const std::filesystem::path& vault) -> std::filesystem::path
{
  auto backup = vault;
  backup += ".bak";
  return backup;
}

// -------------------------------------------------------------------------------------------------

auto epm::vault::inspect_backup(const std::filesystem::path& vault,
                                std::span<const std::byte> password)
    -> std::expected<BackupInfo, std::errc>
{
  const auto backup = backup_path(vault);
  const auto opened = VaultFile::open(backup, password);
  if (!opened)
  {
    return std::unexpected(opened.error());
  }

  std::error_code error;
  BackupInfo info;
  info.saved = std::filesystem::last_write_time(backup, error);
  if (error)
  {
    return std::unexpected(file_error(error));
  }

  const auto& opened_vault = opened->vault();
  for (const auto& entry : opened_vault.entries())
  {
    if (!entry.deleted)
    {
      ++info.entries;
    }
  }
  return info;
}

// -------------------------------------------------------------------------------------------------

auto epm::vault::restore_backup(const std::filesystem::path& vault,
                                std::span<const std::byte> password,
                                std::string_view stamp) -> BackupPathResult
{
  const auto backup = backup_path(vault);
  if (const auto opened = VaultFile::open(backup, password); !opened)
  {
    return std::unexpected(opened.error());
  }

  const auto status = path_status(vault);
  if (!status)
  {
    return std::unexpected(status.error());
  }
  if (std::filesystem::is_directory(*status))
  {
    return std::unexpected(std::errc::is_a_directory);
  }

  std::filesystem::path replaced;
  if (std::filesystem::exists(*status))
  {
    auto moved = move_aside(vault, stamp);
    if (!moved)
    {
      return std::unexpected(moved.error());
    }
    replaced = std::move(*moved);
  }

  const auto copied = copy_backup(backup, vault, replaced, password);
  if (!copied)
  {
    return std::unexpected(copied.error());
  }
  return replaced;
}

// -------------------------------------------------------------------------------------------------
