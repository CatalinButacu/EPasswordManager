#include <algorithm>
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
  constexpr auto fast_parallel_cost = epm::crypto::make_kdf_cost(1, 32, 4);
  constexpr std::string_view format1_fixture{
    "\x45\x50\x4d\x56\x01\x00\x01\x00\x00\x00\x08\x00\x00\x00\x4a\x1b"
    "\x43\x15\x45\x6f\xa0\xe9\xea\x2b\x7b\x4b\x71\xd6\x37\x33\xff\x21"
    "\x8a\x0f\xb1\xa5\x09\x13\x2c\x9a\xff\x4a\x43\xeb\x3f\xed\xaf\x64"
    "\xa3\x89\xf3\x8e\x74\x54\xa2\x0a\x13\xa2\x25\xc1\x43\xdb\x5e\xcf"
    "\xf2\x82\x15\x9b\x03\x43\x86\x35\xe6\x08",
    74};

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
    auto file = VaultFile::create(path, as_bytes("master"), fast_parallel_cost);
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

  auto write_cost_field(const std::filesystem::path& path, std::streamoff offset, char value = 0)
      -> void
  {
    std::fstream file{path, std::ios::binary | std::ios::in | std::ios::out};
    file.seekp(offset);
    const std::array bytes{value, '\0', '\0', '\0'};
    file.write(bytes.data(), bytes.size());
    file.close();
    REQUIRE(file.good());
  }
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("format 2 saves four lanes and restores all entries")
{
  const auto path = fresh_path();
  saved_vault(path);

  auto opened = VaultFile::open(path, as_bytes("master"));
  REQUIRE(opened.has_value());
  const auto& vault = opened->vault();
  const auto entries = vault.entries();
  REQUIRE(entries.size() == 2);

  const auto blob = opened->encrypted_blob(vault);
  REQUIRE(blob.has_value());
  const auto header = std::span{*blob}.first(epm::vault::header_size);
  CHECK(header[4] == std::byte{2});
  CHECK(header[14] == std::byte{4});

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
  write_cost_field(path, 6);
  const auto invalid_passes = VaultFile::open(path, password);
  CHECK(invalid_passes == bad_message);

  std::filesystem::remove(path);
  saved_vault(path);
  write_cost_field(path, 10);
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

TEST_CASE("a pre-change format 1 vault saves and syncs without upgrading")
{
  const auto path = fresh_path();
  const auto password = as_bytes("fixture-password");
  const auto fixture = as_bytes(format1_fixture);
  auto opened = VaultFile::open_blob(path, password, fixture);
  REQUIRE(opened.has_value());
  const auto& original = opened->vault();
  const auto original_entries = original.entries();
  CHECK(original_entries.empty());

  Vault next;
  const auto added = next.add(Entry{.title = "Legacy"});
  REQUIRE(added.has_value());
  const auto saved = opened->save(std::move(next));
  REQUIRE(saved.has_value());

  const auto blob = opened->encrypted_blob(opened->vault());
  REQUIRE(blob.has_value());
  const auto legacy_header = fixture.first(epm::vault::legacy_header_size);
  CHECK(std::ranges::equal(std::span{*blob}.first(legacy_header.size()), legacy_header));

  const auto synced = opened->decrypt_blob(*blob);
  REQUIRE(synced.has_value());
  const auto synced_entries = synced->entries();
  REQUIRE(synced_entries.size() == 1);
  CHECK(synced_entries[0].title == "Legacy");

  const auto reopened = VaultFile::open(path, password);
  REQUIRE(reopened.has_value());
  const auto& current = reopened->vault();
  const auto entries = current.entries();
  REQUIRE(entries.size() == 1);
  CHECK(entries[0].title == "Legacy");

  std::ifstream disk{path, std::ios::binary};
  std::array<char, epm::vault::legacy_header_size> disk_header{};
  disk.read(disk_header.data(), disk_header.size());
  REQUIRE(disk.good());
  CHECK(std::ranges::equal(std::as_bytes(std::span{disk_header}), legacy_header));
  disk.close();
  std::filesystem::remove(path);
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("format 2 rejects invalid lane counts")
{
  const auto path = fresh_path();
  saved_vault(path);
  const auto password = as_bytes("master");
  const auto bad_message = std::unexpected(std::errc::bad_message);

  write_cost_field(path, 14, 0);
  CHECK(VaultFile::open(path, password) == bad_message);
  write_cost_field(path, 14, 17);
  CHECK(VaultFile::open(path, password) == bad_message);

  std::filesystem::remove(path);
  const auto backup = backup_path(path);
  std::filesystem::remove(backup);
}

// -------------------------------------------------------------------------------------------------
