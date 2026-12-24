// Signed update manifests
module;

#include <algorithm>
#include <charconv>
#include <compare>
#include <cstddef>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

module epm.update;

import epm.crypto;

// -------------------------------------------------------------------------------------------------

namespace
{
  auto is_printable(std::string_view text) noexcept -> bool
  {
    return std::ranges::all_of(text, [](char ch) noexcept -> bool
                               { return ch == '\n' || ch == '\r' || (ch >= ' ' && ch <= '~'); });
  }

  // -----------------------------------------------------------------------------------------------

  auto is_sha256(std::string_view text) noexcept -> bool
  {
    if (text.size() != 64)
    {
      return false;
    }

    return std::ranges::all_of(text, [](char ch) noexcept -> bool
                               { return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f'); });
  }

  // -----------------------------------------------------------------------------------------------

  auto valid_url(std::string_view url, bool allow_loopback) noexcept -> bool
  {
    if (url.starts_with("https://"))
    {
      return true;
    }

    constexpr std::string_view prefix = "http://127.0.0.1:";
    if (!allow_loopback)
    {
      return false;
    }
    if (!url.starts_with(prefix))
    {
      return false;
    }

    url.remove_prefix(prefix.size());
    const auto port = url.substr(0, url.find_first_of("/?#"));
    unsigned short number = 0;
    const auto* data = port.data();
    const auto* end = data + port.size();
    const auto result = std::from_chars(data, end, number);
    return result.ec == std::errc{} && result.ptr == end && number != 0;
  }

  // -----------------------------------------------------------------------------------------------

  struct PackageFields
  {
    std::string_view url;
    std::string_view sha256;
    std::string_view size;
  };

  // -----------------------------------------------------------------------------------------------

  auto empty_package(PackageFields fields) noexcept -> bool
  {
    if (!fields.url.empty())
    {
      return false;
    }
    if (!fields.sha256.empty())
    {
      return false;
    }
    return fields.size.empty();
  }

  // -----------------------------------------------------------------------------------------------

  auto parse_package(PackageFields fields, bool allow_loopback)
      -> std::expected<std::optional<epm::update::Package>, std::errc>
  {
    if (empty_package(fields))
    {
      return std::nullopt;
    }

    const auto bad_message = std::unexpected(std::errc::bad_message);
    if (!valid_url(fields.url, allow_loopback))
    {
      return bad_message;
    }
    const auto valid_hash = is_sha256(fields.sha256);
    if (!valid_hash || fields.size.empty())
    {
      return bad_message;
    }

    std::size_t size = 0;
    const auto* data = fields.size.data();
    const auto* end = data + fields.size.size();
    const auto result = std::from_chars(data, end, size);
    if (result.ec != std::errc{} || result.ptr != end || size == 0 || size > 536'870'912)
    {
      return bad_message;
    }

    return epm::update::Package{std::string{fields.url}, std::string{fields.sha256}, size};
  }
  // -----------------------------------------------------------------------------------------------

  struct ManifestFields
  {
    std::string_view product;
    std::string_view version;
    PackageFields windows;
    PackageFields android;
    std::string_view notes;
  };

  auto field_for(ManifestFields& fields, std::string_view key) noexcept -> std::string_view*
  {
    const std::pair<std::string_view, std::string_view*> entries[]{
        {"product", &fields.product},
        {"version", &fields.version},
        {"windows-url", &fields.windows.url},
        {"windows-sha256", &fields.windows.sha256},
        {"windows-size", &fields.windows.size},

        {"android-url", &fields.android.url},
        {"android-sha256", &fields.android.sha256},
        {"android-size", &fields.android.size},
        {"notes", &fields.notes},
    };

    for (const auto& [name, field] : entries)
    {
      if (name == key)
      {
        return field;
      }
    }
    return nullptr;
  }

  // -----------------------------------------------------------------------------------------------

  auto store_field(ManifestFields& fields, std::string_view line) noexcept -> bool
  {
    const auto equals = line.find('=');
    if (equals == std::string_view::npos)
    {
      return false;
    }

    const auto key = line.substr(0, equals);
    const auto value = line.substr(equals + 1);
    auto* field = field_for(fields, key);
    if (field == nullptr || !field->empty())
    {
      return false;
    }

    if (value.empty())
    {
      return false;
    }
    *field = value;
    return true;
  }

  // -----------------------------------------------------------------------------------------------

  auto read_fields(std::string_view text, ManifestFields& fields) noexcept -> bool
  {
    while (!text.empty())
    {
      const auto newline = text.find('\n');
      auto line = text.substr(0, newline);
      text.remove_prefix(newline == std::string_view::npos ? text.size() : newline + 1);
      if (line.ends_with('\r'))
      {
        line.remove_suffix(1);
      }

      const auto blank = line.empty();
      if (!blank && !store_field(fields, line))
      {
        return false;
      }
    }
    return true;
  }
}

// -------------------------------------------------------------------------------------------------

auto epm::update::parse_manifest(std::string_view text, bool allow_loopback)
    -> std::expected<Manifest, std::errc>
{
  const auto bad_message = std::unexpected(std::errc::bad_message);
  if (text.size() > 4096)
  {
    return bad_message;
  }
  if (!is_printable(text))
  {
    return bad_message;
  }

  ManifestFields fields;
  if (!read_fields(text, fields) || fields.product != product_name)
  {
    return bad_message;
  }
  const auto no_notes = fields.notes.empty();
  if (!no_notes && !valid_url(fields.notes, allow_loopback))
  {
    return bad_message;
  }

  const auto version = parse_version(fields.version);
  auto windows_package = parse_package(fields.windows, allow_loopback);
  auto android_package = parse_package(fields.android, allow_loopback);
  if (!version || !windows_package || !android_package || (!*windows_package && !*android_package))
  {
    return bad_message;
  }

  return Manifest{*version, std::move(*windows_package), std::move(*android_package),
                  std::string{fields.notes}};
}

// -------------------------------------------------------------------------------------------------

auto epm::update::check(std::span<const std::byte> manifest, std::span<const std::byte> signature,
                        std::span<const std::byte, epm::crypto::sign_public_size> public_key,
                        Version current, Platform platform, bool allow_loopback)
    -> std::expected<std::optional<Update>, std::errc>
{
  if (signature.size() != epm::crypto::signature_size)
  {
    return std::unexpected(std::errc::bad_message);
  }

  const auto detached = signature.first<epm::crypto::signature_size>();
  if (!epm::crypto::verify(public_key, manifest, detached))
  {
    return std::unexpected(std::errc::bad_message);
  }

  const std::string_view text{reinterpret_cast<const char*>(manifest.data()), manifest.size()};
  auto parsed = parse_manifest(text, allow_loopback);
  if (!parsed)
  {
    return std::unexpected(parsed.error());
  }
  auto& package = platform == Platform::windows ? parsed->windows : parsed->android;
  if (parsed->version <= current || !package)
  {
    return std::nullopt;
  }

  return Update{parsed->version, std::move(package->url), std::move(package->sha256), package->size,
                std::move(parsed->notes)};
}

// -------------------------------------------------------------------------------------------------
