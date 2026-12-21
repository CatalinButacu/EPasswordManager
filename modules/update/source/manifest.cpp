// Signed update manifests
module;

#include <algorithm>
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
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::update::parse_manifest(std::string_view text) -> std::expected<Manifest, std::errc>
{
  const auto bad_message = std::unexpected(std::errc::bad_message);
  if (text.size() > 4096 || !is_printable(text))
  {
    return bad_message;
  }

  std::string_view product;
  std::string_view version_text;
  std::string_view url;
  std::string_view sha256;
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
    else if (key == "url")
    {
      field = &url;
    }
    else if (key == "sha256")
    {
      field = &sha256;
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

  if (product != product_name || !url.starts_with("https://") || !is_sha256(sha256) ||
      (!notes.empty() && !notes.starts_with("https://")))
  {
    return bad_message;
  }

  const auto version = parse_version(version_text);
  if (!version)
  {
    return bad_message;
  }

  return Manifest{*version, std::string{url}, std::string{sha256}, std::string{notes}};
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::update::check(std::span<const std::byte> manifest, std::span<const std::byte> signature,
                        std::span<const std::byte, epm::crypto::sign_public_size> public_key, Version current)
    -> std::expected<std::optional<Manifest>, std::errc>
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
  auto parsed = parse_manifest(text);
  if (!parsed)
  {
    return std::unexpected(parsed.error());
  }
  if (parsed->version <= current)
  {
    return std::nullopt;
  }

  return std::move(*parsed);
}

// ---------------------------------------------------------------------------------------------------------------------
