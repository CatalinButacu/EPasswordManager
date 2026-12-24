#include <array>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <fstream>
#include <ios>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

#include <catch2/catch_test_macros.hpp>

import epm.crypto;
import epm.vault;

using epm::vault::Entry;
using epm::vault::Vault;
using epm::vault::VaultFile;

// -------------------------------------------------------------------------------------------------

namespace
{
  constexpr epm::crypto::KdfCost fast_cost = epm::crypto::make_kdf_cost(1, 8);

  auto as_bytes(std::string_view text) -> std::span<const std::byte>
  {
    return std::as_bytes(std::span{text.data(), text.size()});
  }

  // -----------------------------------------------------------------------------------------------

  auto secret(std::string_view text) -> epm::crypto::SecretText
  {
    return {text.begin(), text.end()};
  }

  // -----------------------------------------------------------------------------------------------

  auto fresh_path() -> std::filesystem::path
  {
    std::array<std::byte, 8> random{};
    const auto filled = epm::crypto::fill_random(random);
    REQUIRE(filled.has_value());
    std::string name = "epm-test-";

    for (const std::byte value : random)
    {
      name += static_cast<char>('a' + (static_cast<unsigned>(value) % 26));
    }
    const auto directory = std::filesystem::temp_directory_path();
    return directory / (name + ".epmv");
  }

  // -----------------------------------------------------------------------------------------------

  auto backup_path(std::filesystem::path path) -> std::filesystem::path
  {
    path += ".bak";
    return path;
  }

  // -----------------------------------------------------------------------------------------------

  auto flip_byte(const std::filesystem::path& path, std::streamoff offset) -> void
  {
    std::fstream file{path, std::ios::binary | std::ios::in | std::ios::out};
    file.seekg(offset);
    char value = 0;
    file.get(value);
    file.seekp(offset);
    file.put(static_cast<char>(value ^ 1));
  }

  // -----------------------------------------------------------------------------------------------

  auto saved_vault(const std::filesystem::path& path) -> void
  {
    auto file = VaultFile::create(path, as_bytes("master"), fast_cost);
    REQUIRE(file.has_value());
    Vault vault;
    const auto bank = vault.add(Entry{.title = "Bank", .password = secret("pw")});
    REQUIRE(bank.has_value());
    const auto mail = vault.add(Entry{.title = "Mail", .notes = secret("pin")});
    REQUIRE(mail.has_value());

    const auto saved = file->save(std::move(vault));
    REQUIRE(saved.has_value());
  }

  // -----------------------------------------------------------------------------------------------

  auto zero_cost_field(const std::filesystem::path& path, std::streamoff offset) -> void
  {
    std::fstream file{path, std::ios::binary | std::ios::in | std::ios::out};
    file.seekp(offset);
    file.write("\0\0\0\0", 4);
    file.close();
    REQUIRE(file.good());
  }
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("save then open with the same password restores all entries")
{
  const auto path = fresh_path();
  saved_vault(path);

  auto opened = VaultFile::open(path, as_bytes("master"));
  REQUIRE(opened.has_value());
  const auto& vault = opened->vault();
  const auto entries = vault.entries();
  REQUIRE(entries.size() == 2);

  CHECK(entries[0].title == "Bank");
  CHECK(entries[0].password == secret("pw"));
  CHECK(entries[1].notes == secret("pin"));
  const auto& searchable = opened->vault();
  const auto found = searchable.search("mail");
  CHECK(found.size() == 1);

  std::filesystem::remove(path);
  const auto backup = backup_path(path);
  std::filesystem::remove(backup);
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("failed save keeps the old entries in memory")
{
  const auto folder = fresh_path();
  const auto created = std::filesystem::create_directories(folder);
  REQUIRE(created);
  const auto path = folder / "vault.epmv";
  const auto password = as_bytes("master");
  auto file = VaultFile::create(path, password, fast_cost);
  REQUIRE(file.has_value());

  Vault vault;
  const auto bank = vault.add(Entry{.title = "Bank"});
  REQUIRE(bank.has_value());
  const auto saved = file->save(std::move(vault));
  REQUIRE(saved.has_value());

  std::filesystem::remove_all(folder);
  Vault next = file->vault();
  const auto mail = next.add(Entry{.title = "Mail"});
  REQUIRE(mail.has_value());
  const auto failed = file->save(std::move(next));
  CHECK(failed == std::unexpected(std::errc::io_error));

  const auto& current = file->vault();
  const auto entries = current.entries();
  CHECK(entries.size() == 1);
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("save keeps the previous file as backup")
{
  const auto path = fresh_path();
  const auto password = as_bytes("master");
  auto file = VaultFile::create(path, password, fast_cost);
  REQUIRE(file.has_value());

  Vault vault;
  const auto bank = vault.add(Entry{.title = "Bank"});
  REQUIRE(bank.has_value());
  const auto first = file->save(std::move(vault));
  REQUIRE(first.has_value());

  Vault next = file->vault();
  const auto mail = next.add(Entry{.title = "Mail"});
  REQUIRE(mail.has_value());
  const auto second = file->save(std::move(next));
  REQUIRE(second.has_value());

  const auto backup = backup_path(path);
  const auto previous = VaultFile::open(backup, password);
  REQUIRE(previous.has_value());
  const auto& previous_vault = previous->vault();
  const auto previous_entries = previous_vault.entries();
  CHECK(previous_entries.size() == 1);

  const auto current = VaultFile::open(path, password);
  REQUIRE(current.has_value());
  const auto& current_vault = current->vault();
  const auto current_entries = current_vault.entries();
  CHECK(current_entries.size() == 2);

  std::filesystem::remove(path);
  std::filesystem::remove(backup);
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("wrong password and changed bytes fail")
{
  const auto path = fresh_path();
  saved_vault(path);
  const auto bad_message = std::unexpected(std::errc::bad_message);
  const auto size = static_cast<std::streamoff>(std::filesystem::file_size(path));

  CHECK(VaultFile::open(path, as_bytes("wrong")) == bad_message);

  flip_byte(path, size - 1);
  CHECK(VaultFile::open(path, as_bytes("master")) == bad_message);
  flip_byte(path, size - 1);

  flip_byte(path, epm::vault::header_size - 1);
  CHECK(VaultFile::open(path, as_bytes("master")) == bad_message);
  flip_byte(path, epm::vault::header_size - 1);

  flip_byte(path, 0);
  CHECK(VaultFile::open(path, as_bytes("master")) == bad_message);
  flip_byte(path, 0);

  {
    const auto opened = VaultFile::open(path, as_bytes("master"));
    CHECK(opened.has_value());
  }
  std::filesystem::remove(path);
  const auto backup = backup_path(path);
  std::filesystem::remove(backup);
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("too low cost in the header is rejected")
{
  const auto path = fresh_path();
  const auto password = as_bytes("master");
  const auto bad_message = std::unexpected(std::errc::bad_message);

  saved_vault(path);
  zero_cost_field(path, 6);
  const auto invalid_passes = VaultFile::open(path, password);
  CHECK(invalid_passes == bad_message);

  std::filesystem::remove(path);
  saved_vault(path);
  zero_cost_field(path, 10);
  const auto invalid_memory = VaultFile::open(path, password);
  CHECK(invalid_memory == bad_message);

  std::filesystem::remove(path);
  const auto backup = backup_path(path);
  std::filesystem::remove(backup);
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("create refuses an existing file and open needs a file")
{
  const auto path = fresh_path();
  saved_vault(path);
  const auto file_exists = std::unexpected(std::errc::file_exists);
  const auto missing = std::unexpected(std::errc::no_such_file_or_directory);

  CHECK(VaultFile::create(path, as_bytes("master"), fast_cost) == file_exists);
  std::filesystem::remove(path);
  CHECK(VaultFile::open(path, as_bytes("master")) == missing);
  const auto backup = backup_path(path);
  std::filesystem::remove(backup);
}

// -------------------------------------------------------------------------------------------------
