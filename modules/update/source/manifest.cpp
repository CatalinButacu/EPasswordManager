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

// ---------------------------------------------------------------------------------------------------------------------

namespace
{
  auto is_printable(std::string_view text) noexcept -> bool
  {
    return std::ranges::all_of(text, [](char ch) noexcept -> bool
                               { return ch == '\n' || ch == '\r' || (ch >= ' ' && ch <= '~'); });
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto is_sha256(std::string_view text) noexcept -> bool
  {
    if (text.size() != 64)
    {
      return false;
    }

    return std::ranges::all_of(text, [](char ch) noexcept -> bool
                               { return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f'); });
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto valid_url(std::string_view url, bool allow_loopback) noexcept -> bool
  {
    if (url.starts_with("https://"))
    {
      return true;
    }

    constexpr std::string_view prefix = "http://127.0.0.1:";
    if (!allow_loopback || !url.starts_with(prefix))
    {
      return false;
    }

    url.remove_prefix(prefix.size());
    const auto port = url.substr(0, url.find_first_of("/?#"));
    unsigned short number = 0;
    const auto* end = port.data() + port.size();
    const auto result = std::from_chars(port.data(), end, number);
    return result.ec == std::errc{} && result.ptr == end && number != 0;
  }

  // -------------------------------------------------------------------------------------------------------------------

  struct PackageFields
  {
    std::string_view url;
    std::string_view sha256;
    std::string_view size;
  };

  // -------------------------------------------------------------------------------------------------------------------

  auto parse_package(PackageFields fields, bool allow_loopback)
      -> std::expected<std::optional<epm::update::Package>, std::errc>
  {
    if (fields.url.empty() && fields.sha256.empty() && fields.size.empty())
    {
      return std::nullopt;
    }
    if (!valid_url(fields.url, allow_loopback) || !is_sha256(fields.sha256) || fields.size.empty())
    {
      return std::unexpected(std::errc::bad_message);
    }

    std::size_t size = 0;
    const auto* end = fields.size.data() + fields.size.size();
    const auto result = std::from_chars(fields.size.data(), end, size);
    if (result.ec != std::errc{} || result.ptr != end || size == 0 || size > 536'870'912)
    {
      return std::unexpected(std::errc::bad_message);
    }

    return epm::update::Package{std::string{fields.url}, std::string{fields.sha256}, size};
  }
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::update::parse_manifest(std::string_view text, bool allow_loopback) -> std::expected<Manifest, std::errc>
{
  const auto bad_message = std::unexpected(std::errc::bad_message);
  if (text.size() > 4096 || !is_printable(text))
  {
    return bad_message;
  }

  std::string_view product;
  std::string_view version_text;
  PackageFields windows;
  PackageFields android;
  std::string_view notes;
  while (!text.empty())
  {
    const auto newline = text.find('\n');
    auto line = text.substr(0, newline);
    text.remove_prefix(newline == std::string_view::npos ? text.size() : newline + 1);
    if (line.ends_with('\r'))
    {
      line.remove_suffix(1);
    }
    if (line.empty())
    {
      continue;
    }

    const auto equals = line.find('=');
    if (equals == std::string_view::npos)
    {
      return bad_message;
    }

    const auto key = line.substr(0, equals);
    const auto value = line.substr(equals + 1);
    std::string_view* field = nullptr;
    if (key == "product")
    {
      field = &product;
    }
    else if (key == "version")
    {
      field = &version_text;
    }
    else if (key == "windows-url")
    {
      field = &windows.url;
    }
    else if (key == "windows-sha256")
    {
      field = &windows.sha256;
    }
    else if (key == "windows-size")
    {
      field = &windows.size;
    }
    else if (key == "android-url")
    {
      field = &android.url;
    }
    else if (key == "android-sha256")
    {
      field = &android.sha256;
    }
    else if (key == "android-size")
    {
      field = &android.size;
    }
    else if (key == "notes")
    {
      field = &notes;
    }

    if (field == nullptr || !field->empty() || value.empty())
    {
      return bad_message;
    }
    *field = value;
  }

  if (product != product_name || (!notes.empty() && !valid_url(notes, allow_loopback)))
  {
    return bad_message;
  }

  const auto version = parse_version(version_text);
  auto windows_package = parse_package(windows, allow_loopback);
  auto android_package = parse_package(android, allow_loopback);
  if (!version || !windows_package || !android_package || (!*windows_package && !*android_package))
  {
    return bad_message;
  }

  return Manifest{*version, std::move(*windows_package), std::move(*android_package), std::string{notes}};
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::update::check(std::span<const std::byte> manifest, std::span<const std::byte> signature,
                        std::span<const std::byte, epm::crypto::sign_public_size> public_key, Version current,
                        Platform platform, bool allow_loopback) -> std::expected<std::optional<Update>, std::errc>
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

// ---------------------------------------------------------------------------------------------------------------------
