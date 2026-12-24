#include <array>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

#include <catch2/catch_test_macros.hpp>

import epm.crypto;
import epm.vault;

using epm::vault::backup_path;
using epm::vault::Entry;
using epm::vault::inspect_backup;
using epm::vault::restore_backup;
using epm::vault::Vault;
using epm::vault::VaultFile;

// -------------------------------------------------------------------------------------------------

namespace
{
  constexpr auto fast_cost = epm::crypto::make_kdf_cost(1, 8);
  constexpr std::string_view stamp = "20261222-153000";

  auto as_bytes(std::string_view text) -> std::span<const std::byte>
  {
    return std::as_bytes(std::span{text.data(), text.size()});
  }

  // -----------------------------------------------------------------------------------------------

  auto fresh_folder() -> std::filesystem::path
  {
    std::array<std::byte, 12> random{};
    const auto filled = epm::crypto::fill_random(random);
    REQUIRE(filled.has_value());
    std::string name = "epm-backup-test-";

    for (const auto value : random)
    {
      name += static_cast<char>('a' + (static_cast<unsigned>(value) % 26));
    }
    const auto folder = std::filesystem::temp_directory_path() / name;
    REQUIRE(std::filesystem::create_directory(folder));
    return folder;
  }

  // -----------------------------------------------------------------------------------------------

  struct BackupTest
  {
    BackupTest() = default;
    BackupTest(const BackupTest&) = delete;
    BackupTest(BackupTest&&) = delete;
    auto operator=(const BackupTest&) -> BackupTest& = delete;
    auto operator=(BackupTest&&) -> BackupTest& = delete;

    std::filesystem::path folder = fresh_folder();
    std::filesystem::path path = folder / "vault.epmv";
    std::filesystem::path backup = folder / "vault.epmv.bak";
    std::filesystem::path replaced = folder / "vault.epmv.replaced-20261222-153000";
    std::span<const std::byte> password = as_bytes("master");

    ~BackupTest()
    {
      std::error_code ignored;
      std::filesystem::remove_all(folder, ignored);
    }
  };

  // -----------------------------------------------------------------------------------------------

  auto add_deleted_entry(Vault& vault) -> void
  {
    const auto removed = vault.add(Entry{.title = "Old entry"});
    REQUIRE(removed.has_value());
    const auto deleted = vault.remove(*removed);
    REQUIRE(deleted.has_value());
  }

  // -----------------------------------------------------------------------------------------------

  auto save_versions(const BackupTest& test, bool include_deleted = false) -> void
  {
    auto file = VaultFile::create(test.path, test.password, fast_cost);
    REQUIRE(file.has_value());
    Vault vault;
    const auto bank = vault.add(Entry{.title = "Bank"});
    REQUIRE(bank.has_value());
    const auto mail = vault.add(Entry{.title = "Mail"});
    REQUIRE(mail.has_value());

    if (include_deleted)
    {
      add_deleted_entry(vault);
    }
    const auto saved = file->save(std::move(vault));
    REQUIRE(saved.has_value());

    Vault next = file->vault();
    const auto added = next.add(Entry{.title = "New entry"});
    REQUIRE(added.has_value());
    const auto updated = file->save(std::move(next));
    REQUIRE(updated.has_value());
  }

  // -----------------------------------------------------------------------------------------------

  auto read_bytes(const std::filesystem::path& path) -> std::string
  {
    std::ifstream file{path, std::ios::binary};
    REQUIRE(file.is_open());
    return {std::istreambuf_iterator<char>{file}, std::istreambuf_iterator<char>{}};
  }

  // -----------------------------------------------------------------------------------------------

  auto write_bytes(const std::filesystem::path& path, std::string_view bytes) -> void
  {
    std::ofstream file{path, std::ios::binary | std::ios::trunc};
    file << bytes;
    file.close();
    REQUIRE(file.good());
  }
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("inspecting a missing vault backup reports a missing file")
{
  const BackupTest test;
  {
    const auto created = VaultFile::create(test.path, test.password, fast_cost);
    REQUIRE(created.has_value());
  }
  const auto info = inspect_backup(test.path, test.password);
  CHECK(info == std::unexpected(std::errc::no_such_file_or_directory));
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("inspecting the vault backup reports its live entries and write time")
{
  const BackupTest test;
  bool include_deleted = false;
  SECTION("only live entries")
  {
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("with a deleted entry")
  {
    include_deleted = true;
  }
  save_versions(test, include_deleted);

  CHECK(backup_path(test.path) == test.backup);
  const auto info = inspect_backup(test.path, test.password);
  REQUIRE(info.has_value());
  CHECK(info->entries == 2);
  CHECK((info->saved == std::filesystem::last_write_time(test.backup)));
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("the wrong backup password leaves both vault files untouched")
{
  const BackupTest test;
  save_versions(test);
  const auto vault_bytes = read_bytes(test.path);
  const auto backup_bytes = read_bytes(test.backup);
  const auto wrong = as_bytes("wrong");
  const auto opened = VaultFile::open(test.backup, wrong);
  REQUIRE_FALSE(opened.has_value());

  const auto info = inspect_backup(test.path, wrong);
  CHECK(info == std::unexpected(opened.error()));
  const auto result = restore_backup(test.path, wrong, stamp);
  CHECK(result == std::unexpected(opened.error()));
  CHECK(read_bytes(test.path) == vault_bytes);
  CHECK(read_bytes(test.backup) == backup_bytes);
  CHECK_FALSE(std::filesystem::exists(test.replaced));
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("restoring a vault backup keeps the backup and preserves a damaged vault")
{
  const BackupTest test;
  save_versions(test);
  const auto backup_bytes = read_bytes(test.backup);
  constexpr std::string_view garbage = "not a vault";
  write_bytes(test.path, garbage);

  const auto replaced = restore_backup(test.path, test.password, stamp);
  REQUIRE(replaced.has_value());
  CHECK(*replaced == test.replaced);
  CHECK(read_bytes(test.replaced) == garbage);
  CHECK(read_bytes(test.backup) == backup_bytes);

  const auto opened = VaultFile::open(test.path, test.password);
  REQUIRE(opened.has_value());
  const auto& vault = opened->vault();
  const auto entries = vault.entries();
  REQUIRE(entries.size() == 2);
  CHECK(entries[0].title == "Bank");
  CHECK(entries[1].title == "Mail");
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("restoring a missing vault does not create a replaced file")
{
  const BackupTest test;
  save_versions(test);
  const auto backup_bytes = read_bytes(test.backup);
  REQUIRE(std::filesystem::remove(test.path));

  const auto replaced = restore_backup(test.path, test.password, stamp);
  REQUIRE(replaced.has_value());
  CHECK(replaced->empty());
  CHECK_FALSE(std::filesystem::exists(test.replaced));
  CHECK(read_bytes(test.path) == backup_bytes);
  CHECK(read_bytes(test.backup) == backup_bytes);
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("restoring a vault backup refuses to overwrite an existing replaced file")
{
  const BackupTest test;
  save_versions(test);
  const auto vault_bytes = read_bytes(test.path);
  const auto backup_bytes = read_bytes(test.backup);
  constexpr std::string_view previous = "previous replacement";
  write_bytes(test.replaced, previous);

  const auto result = restore_backup(test.path, test.password, stamp);
  CHECK(result == std::unexpected(std::errc::file_exists));
  CHECK(read_bytes(test.path) == vault_bytes);
  CHECK(read_bytes(test.backup) == backup_bytes);
  CHECK(read_bytes(test.replaced) == previous);
}

// -------------------------------------------------------------------------------------------------
