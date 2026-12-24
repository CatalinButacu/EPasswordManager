module;

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <expected>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iterator>
#include <memory>
#include <span>
#include <system_error>
#include <utility>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <io.h>
#include <windows.h>
#else
#include <unistd.h>
#endif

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

  struct FileCloser
  {
    auto operator()(std::FILE* file) const noexcept -> void
    {
      std::fclose(file);
    }
  };

  // -------------------------------------------------------------------------------------------------------------------

  auto write_file(const std::filesystem::path& path, std::span<const std::byte> header,
                  std::span<const std::byte> sealed) -> std::expected<void, std::errc>
  {
    auto temporary = path;
    temporary += ".tmp";
    const auto* temporary_name = temporary.c_str();
#if defined(_WIN32)
    std::unique_ptr<std::FILE, FileCloser> file{_wfopen(temporary_name, L"wb")};
#else
    std::unique_ptr<std::FILE, FileCloser> file{std::fopen(temporary_name, "wb")};
#endif
    const auto fail = [&file, &temporary]() -> std::expected<void, std::errc>
    {
      file.reset();
      std::error_code ignored;
      std::filesystem::remove(temporary, ignored);
      return std::unexpected(std::errc::io_error);
    };
    if (!file)
    {
      return fail();
    }

    auto* stream = file.get();
    const auto* header_data = header.data();
    const auto header_size = header.size();
    const auto header_written = std::fwrite(header_data, 1, header_size, stream);
    if (header_written != header_size)
    {
      return fail();
    }
    const auto* sealed_data = sealed.data();
    const auto sealed_size = sealed.size();
    const auto sealed_written = std::fwrite(sealed_data, 1, sealed_size, stream);
    if (sealed_written != sealed_size)
    {
      return fail();
    }
    const auto flushed = std::fflush(stream);
    if (flushed != 0)
    {
      return fail();
    }
#if defined(_WIN32)
    const auto descriptor = _fileno(stream);
    const auto synced = _commit(descriptor);
#else
    const auto descriptor = fileno(stream);
    const auto synced = fsync(descriptor);
#endif
    if (synced != 0)
    {
      return fail();
    }
    auto* closing = file.release();
    const auto closed = std::fclose(closing);
    if (closed != 0)
    {
      return fail();
    }

    std::error_code error;
    const auto exists = std::filesystem::exists(path, error);
    if (error)
    {
      return fail();
    }
    if (exists)
    {
      auto backup = path;
      backup += ".bak";
      const auto copied =
          std::filesystem::copy_file(path, backup, std::filesystem::copy_options::overwrite_existing, error);
      if (!copied)
      {
        return fail();
      }
    }

#if defined(_WIN32)
    const auto* path_name = path.c_str();
    const auto moved = MoveFileExW(temporary_name, path_name, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    if (!moved)
    {
      return fail();
    }
#else
    std::filesystem::rename(temporary, path, error);
    if (error)
    {
      return fail();
    }
#endif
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

  const auto saved = file.save(Vault{});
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

  return open_blob(std::move(path), password, std::as_bytes(std::span{*data}));
}

// ---------------------------------------------------------------------------------------------------------------------

auto VaultFile::open_blob(std::filesystem::path path, std::span<const std::byte> password,
                          std::span<const std::byte> bytes) -> std::expected<VaultFile, std::errc>
{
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

  file.key_ = std::move(*key);
  auto vault = file.decrypt_blob(bytes);
  if (!vault)
  {
    return std::unexpected(vault.error());
  }

  file.vault_ = std::move(*vault);
  return file;
}

// ---------------------------------------------------------------------------------------------------------------------

auto VaultFile::save(Vault next) -> std::expected<void, std::errc>
{
  const auto blob = encrypted_blob(next);
  if (!blob)
  {
    return std::unexpected(blob.error());
  }
  const std::span<const std::byte> bytes{*blob};
  const auto saved = write_file(path_, bytes.first(header_size), bytes.subspan(header_size));
  if (!saved)
  {
    return std::unexpected(saved.error());
  }
  vault_ = std::move(next);
  return {};
}

// ---------------------------------------------------------------------------------------------------------------------

auto VaultFile::vault() const noexcept -> const Vault&
{
  return vault_;
}

// ---------------------------------------------------------------------------------------------------------------------

auto VaultFile::encrypted_blob(const Vault& vault) const -> std::expected<std::vector<std::byte>, std::errc>
{
  auto header = header_bytes(cost_, salt_);
  const auto body = epm::vault::encode(vault.entries());
  const auto sealed = epm::crypto::seal(key_.bytes(), body, header);
  if (!sealed)
  {
    return std::unexpected(sealed.error());
  }
  header.insert(header.end(), sealed->begin(), sealed->end());
  return header;
}

// ---------------------------------------------------------------------------------------------------------------------

auto VaultFile::decrypt_blob(std::span<const std::byte> blob) const -> std::expected<Vault, std::errc>
{
  const auto header = header_bytes(cost_, salt_);
  if (blob.size() < header_size || !std::ranges::equal(blob.first(header_size), header))
  {
    return std::unexpected(std::errc::bad_message);
  }
  const auto plain = epm::crypto::open(key_.bytes(), blob.subspan(header_size), header);
  if (!plain)
  {
    return std::unexpected(plain.error());
  }
  auto entries = epm::vault::decode(plain->bytes());
  if (!entries)
  {
    return std::unexpected(entries.error());
  }
  return Vault{std::move(*entries)};
}

// ---------------------------------------------------------------------------------------------------------------------

auto VaultFile::derive_subkey(std::span<const char, 8> context) const
    -> std::expected<epm::crypto::SecretBuffer, std::errc>
{
  return epm::crypto::derive_subkey(key_.bytes(), context);
}

// ---------------------------------------------------------------------------------------------------------------------
