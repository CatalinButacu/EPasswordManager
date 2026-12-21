// Update manifest parsing
#include <cstddef>
#include <expected>
#include <string>
#include <string_view>
#include <system_error>

#include <catch2/catch_test_macros.hpp>

import epm.update;

using epm::update::parse_manifest;
using epm::update::Version;

// ---------------------------------------------------------------------------------------------------------------------

namespace
{
  constexpr std::string_view product = "product=EPasswordManager\n";
  constexpr std::string_view version = "version=2.1.0\n";
  constexpr std::string_view url = "url=https://example.com/update.zip?release=2\n";
  constexpr std::string_view sha256 = "sha256=0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
  constexpr std::string_view notes = "notes=https://example.com/notes";

  // -------------------------------------------------------------------------------------------------------------------

  auto manifest_text(std::string_view product_line = product, std::string_view version_line = version,
                     std::string_view url_line = url, std::string_view sha256_line = sha256) -> std::string
  {
    std::string text{product_line};
    text.append(version_line);
    text.append(url_line);
    text.append(sha256_line);
    return text;
  }
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("parse a valid update manifest")
{
  auto text = manifest_text();
  std::string_view expected_notes;

  SECTION("without notes")
  {
  }

  SECTION("with a blank line and notes")
  {
    text.append("\n\n");
    text.append(notes);
    expected_notes = "https://example.com/notes";
  }

  SECTION("with CRLF and notes")
  {
    text.append("\n");
    text.append(notes);
    text.append("\n");
    for (std::size_t pos = text.find('\n'); pos != std::string::npos; pos = text.find('\n', pos + 2))
    {
      text.insert(pos, 1, '\r');
    }
    expected_notes = "https://example.com/notes";
  }

  SECTION("at the size limit")
  {
    text.insert(0, 4096 - text.size(), '\n');
  }

  const auto manifest = parse_manifest(text);
  REQUIRE(manifest.has_value());
  const Version expected_version{2, 1, 0};
  const auto expected_sha256 = sha256.substr(7);
  CHECK(manifest->version == expected_version);
  CHECK(manifest->url == "https://example.com/update.zip?release=2");
  CHECK(manifest->sha256 == expected_sha256);
  CHECK(manifest->notes == expected_notes);
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("reject an invalid update manifest")
{
  auto text = manifest_text();

  SECTION("line without equals")
  {
    text.append("\nnotes");
  }

  SECTION("unknown key")
  {
    text.append("\nother=value");
  }

  SECTION("repeated key")
  {
    text.append("\n");
    text.append(version);
  }

  SECTION("missing product")
  {
    text = manifest_text("");
  }

  SECTION("missing version")
  {
    text = manifest_text(product, "");
  }

  SECTION("missing URL")
  {
    text = manifest_text(product, version, "");
  }

  SECTION("missing SHA-256")
  {
    text = manifest_text(product, version, url, "");
  }

  SECTION("wrong product")
  {
    text = manifest_text("product=Other\n");
  }

  SECTION("invalid version")
  {
    text = manifest_text(product, "version=02.1.0\n");
  }

  SECTION("URL is not HTTPS")
  {
    text = manifest_text(product, version, "url=http://example.com/update.zip\n");
  }

  SECTION("SHA-256 is too short")
  {
    text.pop_back();
  }

  SECTION("SHA-256 is too long")
  {
    text.push_back('0');
  }

  SECTION("SHA-256 has uppercase hex")
  {
    text.back() = 'F';
  }

  SECTION("SHA-256 has non-hex characters")
  {
    text.back() = 'g';
  }

  SECTION("notes URL is not HTTPS")
  {
    text.append("\nnotes=http://example.com/notes");
  }

  SECTION("notes is present but empty")
  {
    text.append("\nnotes=");
  }

  SECTION("a byte that is not printable ASCII")
  {
    text.append("\nnotes=https://example.com/caf\xc3\xa9");
  }

  SECTION("a control character")
  {
    text.append("\nnotes=https://example.com/\t");
  }

  SECTION("over the size limit")
  {
    text.insert(0, 4097 - text.size(), '\n');
  }

  const auto manifest = parse_manifest(text);
  REQUIRE_FALSE(manifest.has_value());
  CHECK(manifest.error() == std::errc::bad_message);
}

// ---------------------------------------------------------------------------------------------------------------------
