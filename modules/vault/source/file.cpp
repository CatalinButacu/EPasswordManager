module;

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iterator>
#include <span>
#include <system_error>
#include <utility>
#include <vector>

module epm.vault;

import epm.crypto;
import :bytes;

using epm::crypto::KdfCost;
using epm::vault::Vault;
using epm::vault::VaultFile;
using epm::vault::detail::put;
using epm::vault::detail::Reader;

// ---------------------------------------------------------------------------------------------------------------------

namespace
{
  auto header_bytes(KdfCost cost, std::span<const std::byte> salt) -> std::vector<std::byte>
  {
    std::vector<std::byte> out;
    out.insert(out.end(), epm::vault::file_magic.begin(), epm::vault::file_magic.end());
    put(out, epm::vault::file_format);
    put(out, cost.passes);
    put(out, cost.memory_kib);
    out.insert(out.end(), salt.begin(), salt.end());
    return out;
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto read_file(const std::filesystem::path& path) -> std::expected<std::vector<char>, std::errc>
  {
    std::ifstream file{path, std::ios::binary};
    if (!file)
    {
      return std::unexpected(std::errc::no_such_file_or_directory);
    }
    return std::vector<char>{std::istreambuf_iterator<char>{file}, std::istreambuf_iterator<char>{}};
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto write_part(std::ofstream& file, std::span<const std::byte> part) -> void
  {
    const auto* data = reinterpret_cast<const char*>(part.data());
    file.write(data, static_cast<std::streamsize>(part.size()));
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto write_file(const std::filesystem::path& path, std::span<const std::byte> header,
                  std::span<const std::byte> sealed) -> std::expected<void, std::errc>
  {
    auto temporary = path;
    temporary += ".tmp";
    {
      std::ofstream file{temporary, std::ios::binary | std::ios::trunc};
      write_part(file, header);
      write_part(file, sealed);
      file.flush();
      if (!file)
      {
        return std::unexpected(std::errc::io_error);
      }
    }

    std::error_code error;
    std::filesystem::rename(temporary, path, error);
    if (error)
    {
      return std::unexpected(std::errc::io_error);
    }
    return {};
  }
}

// ---------------------------------------------------------------------------------------------------------------------

auto VaultFile::create(std::filesystem::path path, std::span<const std::byte> password, KdfCost cost)
    -> std::expected<VaultFile, std::errc>
{
  std::error_code error;
  if (std::filesystem::exists(path, error))
  {
    return std::unexpected(std::errc::file_exists);
  }

  VaultFile file;
  file.path_ = std::move(path);
  file.cost_ = cost;
  const auto filled = epm::crypto::fill_random(file.salt_);
  if (!filled)
  {
    return std::unexpected(filled.error());
  }

  auto key = epm::crypto::derive_key(password, file.salt_, cost);
  if (!key)
  {
    return std::unexpected(key.error());
  }
  file.key_ = std::move(*key);

  const auto saved = file.save();
  if (!saved)
  {
    return std::unexpected(saved.error());
  }
  return file;
}

// ---------------------------------------------------------------------------------------------------------------------

auto VaultFile::open(std::filesystem::path path, std::span<const std::byte> password)
    -> std::expected<VaultFile, std::errc>
{
  const auto data = read_file(path);
  if (!data)
  {
    return std::unexpected(data.error());
  }

  const auto bytes = std::as_bytes(std::span{*data});
  if (bytes.size() < header_size)
  {
    return std::unexpected(std::errc::bad_message);
  }

  const auto header = bytes.first(header_size);
  Reader reader{header};
  const auto magic = reader.take(file_magic.size());
  const auto format = reader.get<std::uint16_t>();
  const auto passes = reader.get<std::uint32_t>();
  const auto memory_kib = reader.get<std::uint32_t>();
  const auto salt = reader.take(epm::crypto::salt_size);
  if (!magic || !format || !passes || !memory_kib || !salt)
  {
    return std::unexpected(std::errc::bad_message);
  }
  if (!std::ranges::equal(*magic, file_magic))
  {
    return std::unexpected(std::errc::bad_message);
  }
  if (*format != file_format)
  {
    return std::unexpected(std::errc::not_supported);
  }
  if (*passes > max_kdf_passes || *memory_kib > max_kdf_memory_kib)
  {
    return std::unexpected(std::errc::bad_message);
  }
  const KdfCost cost{*passes, *memory_kib};
  if (!epm::crypto::is_valid(cost))
  {
    return std::unexpected(std::errc::bad_message);
  }

  VaultFile file;
  file.path_ = std::move(path);
  file.cost_ = cost;
  std::ranges::copy(*salt, file.salt_.begin());

  auto key = epm::crypto::derive_key(password, file.salt_, file.cost_);
  if (!key)
  {
    return std::unexpected(key.error());
  }

  const auto plain = epm::crypto::open(key->bytes(), bytes.subspan(header_size), header);
  if (!plain)
  {
    return std::unexpected(plain.error());
  }

  auto entries = epm::vault::decode(plain->bytes());
  if (!entries)
  {
    return std::unexpected(entries.error());
  }

  file.key_ = std::move(*key);
  file.vault_ = Vault{std::move(*entries)};
  return file;
}

// ---------------------------------------------------------------------------------------------------------------------

auto VaultFile::save() -> std::expected<void, std::errc>
{
  const auto header = header_bytes(cost_, salt_);
  const auto body = epm::vault::encode(vault_.entries());
  const auto sealed = epm::crypto::seal(key_.bytes(), body, header);
  if (!sealed)
  {
    return std::unexpected(sealed.error());
  }
  return write_file(path_, header, *sealed);
}

// ---------------------------------------------------------------------------------------------------------------------

auto VaultFile::vault() noexcept -> Vault&
{
  return vault_;
}

// ---------------------------------------------------------------------------------------------------------------------
