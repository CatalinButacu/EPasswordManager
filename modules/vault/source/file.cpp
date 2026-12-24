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

// -------------------------------------------------------------------------------------------------

namespace
{
  using ByteView = std::span<const std::byte>;
  using FileBytes = std::vector<std::byte>;
  using VaultFileResult = std::expected<VaultFile, std::errc>;

  auto header_bytes(std::uint16_t format, KdfCost cost, ByteView salt) -> FileBytes
  {
    FileBytes out;
    out.insert(out.end(), epm::vault::file_magic.begin(), epm::vault::file_magic.end());
    put(out, format);
    put(out, cost.passes);
    put(out, cost.memory_kib);
    if (format == epm::vault::file_format)
    {
      put(out, cost.lanes);
    }

    out.insert(out.end(), salt.begin(), salt.end());
    return out;
  }

  // -----------------------------------------------------------------------------------------------

  struct ParsedHeader
  {
    std::uint16_t format;
    KdfCost cost;
    ByteView salt;
  };

  // -----------------------------------------------------------------------------------------------

  auto valid_file_cost(KdfCost cost) -> bool
  {
    using namespace epm::vault;
    const auto valid = epm::crypto::is_valid(cost);
    return valid && cost.passes <= max_kdf_passes && cost.memory_kib <= max_kdf_memory_kib;
  }

  // -----------------------------------------------------------------------------------------------

  auto parse_cost(Reader& reader, std::uint16_t format) -> std::expected<KdfCost, std::errc>
  {
    const auto passes = reader.get<std::uint32_t>();
    const auto memory_kib = reader.get<std::uint32_t>();
    const auto lanes = format == epm::vault::legacy_file_format
        ? std::expected<std::uint32_t, std::errc>{1}
        : reader.get<std::uint32_t>();
    if (!passes || !memory_kib || !lanes)
    {
      return std::unexpected(std::errc::bad_message);
    }

    const KdfCost cost{*passes, *memory_kib, *lanes};
    if (!valid_file_cost(cost))
    {
      return std::unexpected(std::errc::bad_message);
    }
    return cost;
  }

  // -----------------------------------------------------------------------------------------------

  auto parse_header(ByteView bytes) -> std::expected<ParsedHeader, std::errc>
  {
    using namespace epm::vault;

    if (bytes.size() < legacy_header_size)
    {
      return std::unexpected(std::errc::bad_message);
    }

    Reader reader{bytes};
    const auto magic = reader.take(file_magic.size());
    const auto format = reader.get<std::uint16_t>();
    if (!magic || !format || !std::ranges::equal(*magic, file_magic))
    {
      return std::unexpected(std::errc::bad_message);
    }
    if (*format != legacy_file_format && *format != file_format)
    {
      return std::unexpected(std::errc::not_supported);
    }

    const auto cost = parse_cost(reader, *format);
    const auto salt = reader.take(epm::crypto::salt_size);
    if (!cost || !salt)
    {
      return std::unexpected(std::errc::bad_message);
    }
    return ParsedHeader{*format, *cost, *salt};
  }

  // -----------------------------------------------------------------------------------------------

  auto read_file(const std::filesystem::path& path) -> std::expected<std::vector<char>, std::errc>
  {
    std::ifstream file{path, std::ios::binary};
    if (!file)
    {
      return std::unexpected(std::errc::no_such_file_or_directory);
    }
    using FileIterator = std::istreambuf_iterator<char>;
    return std::vector<char>{FileIterator{file}, FileIterator{}};
  }

  // -----------------------------------------------------------------------------------------------

  struct FileCloser
  {
    auto operator()(std::FILE* file) const noexcept -> void
    {
      std::fclose(file);
    }
  };

  using FileStream = std::unique_ptr<std::FILE, FileCloser>;

  // -----------------------------------------------------------------------------------------------

  auto write_bytes(std::FILE* stream, ByteView bytes) -> bool
  {
    const auto size = bytes.size();
    return std::fwrite(bytes.data(), 1, size, stream) == size;
  }

  // -----------------------------------------------------------------------------------------------

  auto flush_and_sync(std::FILE* stream) -> bool
  {
    if (std::fflush(stream) != 0)
    {
      return false;
    }

#if defined(_WIN32)
    const auto descriptor = _fileno(stream);
    return _commit(descriptor) == 0;
#else
    const auto descriptor = fileno(stream);
    return fsync(descriptor) == 0;
#endif
  }

  // -----------------------------------------------------------------------------------------------

  auto write_and_close(FileStream& file, ByteView bytes) -> bool
  {
    auto* stream = file.get();
    if (!write_bytes(stream, bytes))
    {
      return false;
    }
    if (!flush_and_sync(stream))
    {
      return false;
    }
    return std::fclose(file.release()) == 0;
  }

  // -----------------------------------------------------------------------------------------------

  auto back_up_existing(const std::filesystem::path& path) -> bool
  {
    std::error_code error;
    const auto exists = std::filesystem::exists(path, error);
    if (error)
    {
      return false;
    }
    if (!exists)
    {
      return true;
    }

    auto backup = path;
    backup += ".bak";
    return std::filesystem::copy_file(path, backup,
                                      std::filesystem::copy_options::overwrite_existing, error);
  }

  // -----------------------------------------------------------------------------------------------

  auto replace_file(const std::filesystem::path& temporary, const std::filesystem::path& path)
      -> bool
  {
#if defined(_WIN32)
    return MoveFileExW(temporary.c_str(), path.c_str(),
                       MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
#else
    std::error_code error;
    std::filesystem::rename(temporary, path, error);
    return !error;
#endif
  }

  // -----------------------------------------------------------------------------------------------

  auto discard_temporary(FileStream& file, const std::filesystem::path& temporary)
      -> std::unexpected<std::errc>
  {
    file.reset();
    std::error_code ignored;
    std::filesystem::remove(temporary, ignored);
    return std::unexpected(std::errc::io_error);
  }

  // -----------------------------------------------------------------------------------------------

  auto write_file(const std::filesystem::path& path, ByteView bytes)
      -> std::expected<void, std::errc>
  {
    auto temporary = path;
    temporary += ".tmp";
    const auto* temporary_name = temporary.c_str();
#if defined(_WIN32)
    FileStream file{_wfopen(temporary_name, L"wb")};
#else
    FileStream file{std::fopen(temporary_name, "wb")};
#endif
    if (!file)
    {
      return discard_temporary(file, temporary);
    }

    if (!write_and_close(file, bytes))
    {
      return discard_temporary(file, temporary);
    }

    if (!back_up_existing(path))
    {
      return discard_temporary(file, temporary);
    }
    if (!replace_file(temporary, path))
    {
      return discard_temporary(file, temporary);
    }
    return {};
  }
}

// -------------------------------------------------------------------------------------------------

auto VaultFile::create(std::filesystem::path path, ByteView password, KdfCost cost)
    -> VaultFileResult
{
  std::error_code error;
  if (std::filesystem::exists(path, error))
  {
    return std::unexpected(std::errc::file_exists);
  }
  if (!valid_file_cost(cost))
  {
    return std::unexpected(std::errc::invalid_argument);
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

// -------------------------------------------------------------------------------------------------

auto VaultFile::open(std::filesystem::path path, ByteView password) -> VaultFileResult
{
  const auto data = read_file(path);
  if (!data)
  {
    return std::unexpected(data.error());
  }

  return open_blob(std::move(path), password, std::as_bytes(std::span{*data}));
}

// -------------------------------------------------------------------------------------------------

auto VaultFile::open_blob(std::filesystem::path path, ByteView password, ByteView bytes)
    -> VaultFileResult
{
  const auto header = parse_header(bytes);
  if (!header)
  {
    return std::unexpected(header.error());
  }

  VaultFile file;
  file.path_ = std::move(path);
  file.format_ = header->format;
  file.cost_ = header->cost;
  std::ranges::copy(header->salt, file.salt_.begin());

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

// -------------------------------------------------------------------------------------------------

auto VaultFile::save(Vault next) -> std::expected<void, std::errc>
{
  const auto blob = encrypted_blob(next);
  if (!blob)
  {
    return std::unexpected(blob.error());
  }
  const auto saved = write_file(path_, *blob);
  if (!saved)
  {
    return std::unexpected(saved.error());
  }

  vault_ = std::move(next);
  return {};
}

// -------------------------------------------------------------------------------------------------

auto VaultFile::vault() const noexcept -> const Vault&
{
  return vault_;
}

// -------------------------------------------------------------------------------------------------

auto VaultFile::encrypted_blob(const Vault& vault) const -> std::expected<FileBytes, std::errc>
{
  auto header = header_bytes(format_, cost_, salt_);
  const auto body = epm::vault::encode(vault.entries());
  const auto sealed = epm::crypto::seal(key_.bytes(), body, header);
  if (!sealed)
  {
    return std::unexpected(sealed.error());
  }
  header.insert(header.end(), sealed->begin(), sealed->end());
  return header;
}

// -------------------------------------------------------------------------------------------------

auto VaultFile::decrypt_blob(ByteView blob) const -> std::expected<Vault, std::errc>
{
  const auto header = header_bytes(format_, cost_, salt_);
  const auto size = header.size();
  if (blob.size() < size)
  {
    return std::unexpected(std::errc::bad_message);
  }
  if (!std::ranges::equal(blob.first(size), header))
  {
    return std::unexpected(std::errc::bad_message);
  }

  const auto plain = epm::crypto::open(key_.bytes(), blob.subspan(size), header);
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

// -------------------------------------------------------------------------------------------------

auto VaultFile::derive_subkey(std::span<const char, 8> context) const
    -> std::expected<epm::crypto::SecretBuffer, std::errc>
{
  return epm::crypto::derive_subkey(key_.bytes(), context);
}

// -------------------------------------------------------------------------------------------------
