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

// -------------------------------------------------------------------------------------------------

namespace
{
  constexpr std::string_view product = "product=EPasswordManager\n";
  constexpr std::string_view version = "version=2.1.0\n";
  constexpr std::string_view url = "windows-url=https://example.com/update.exe?release=2\n";
  constexpr std::string_view sha256 =
      "windows-sha256=0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
  constexpr std::string_view size = "windows-size=536870912\n";
  constexpr std::string_view notes = "notes=https://example.com/notes";

  // -----------------------------------------------------------------------------------------------

  auto manifest_text(std::string_view product_line = product,
                     std::string_view version_line = version,
                     std::string_view url_line = url, std::string_view sha256_line = sha256,
                     std::string_view size_line = size) -> std::string
  {
    std::string text{product_line};
    text.append(version_line);
    text.append(url_line);
    text.append(size_line);
    text.append(sha256_line);
    return text;
  }
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("parse a valid update manifest")
{
  auto text = manifest_text();
  std::string_view expected_notes;

  SECTION("without notes")
  {
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("with a blank line and notes")
  {
    text.append("\n\n");
    text.append(notes);
    expected_notes = "https://example.com/notes";
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("with CRLF and notes")
  {
    text.append("\n");
    text.append(notes);
    text.append("\n");
    for (auto pos = text.find('\n'); pos != std::string::npos; pos = text.find('\n', pos + 2))
    {
      text.insert(pos, 1, '\r');
    }
    expected_notes = "https://example.com/notes";
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("at the size limit")
  {
    text.insert(0, 4096 - text.size(), '\n');
  }

  const auto manifest = parse_manifest(text);
  REQUIRE(manifest.has_value());
  const Version expected_version{2, 1, 0};
  const auto expected_sha256 = sha256.substr(15);
  CHECK(manifest->version == expected_version);
  REQUIRE(manifest->windows.has_value());

  CHECK(manifest->windows->url == "https://example.com/update.exe?release=2");
  CHECK(manifest->windows->sha256 == expected_sha256);
  CHECK(manifest->windows->size == 536'870'912);
  CHECK_FALSE(manifest->android.has_value());
  CHECK(manifest->notes == expected_notes);
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("reject an invalid update manifest")
{
  auto text = manifest_text();

  SECTION("line without equals")
  {
    text.append("\nnotes");
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("unknown key")
  {
    text.append("\nother=value");
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("repeated key")
  {
    text.append("\n");
    text.append(version);
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("missing product")
  {
    text = manifest_text("");
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("missing version")
  {
    text = manifest_text(product, "");
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("missing URL")
  {
    text = manifest_text(product, version, "");
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("missing SHA-256")
  {
    text = manifest_text(product, version, url, "");
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("missing size")
  {
    text = manifest_text(product, version, url, sha256, "");
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("no platform")
  {
    text = manifest_text(product, version, "", "", "");
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("partial Android package even with a valid Windows package")
  {
    text.append("\nandroid-url=https://example.com/update.apk");
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("legacy URL field")
  {
    text.append("\nurl=https://example.com/update.exe");
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("invalid size")
  {
    for (const auto field :
         {"windows-size=0\n", "windows-size=536870913\n", "windows-size=+1\n", "windows-size=1e2\n",
          "windows-size=1 \n", "windows-size=9999999999999999999999\n"})
    {
      const auto manifest = parse_manifest(manifest_text(product, version, url, sha256, field));
      CHECK_FALSE(manifest.has_value());
    }
    text = manifest_text(product, version, url, sha256, "windows-size=\n");
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("wrong product")
  {
    text = manifest_text("product=Other\n");
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("invalid version")
  {
    text = manifest_text(product, "version=02.1.0\n");
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("URL is not HTTPS")
  {
    text = manifest_text(product, version, "windows-url=http://example.com/update.exe\n");
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("SHA-256 is too short")
  {
    text.pop_back();
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("SHA-256 is too long")
  {
    text.push_back('0');
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("SHA-256 has uppercase hex")
  {
    text.back() = 'F';
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("SHA-256 has non-hex characters")
  {
    text.back() = 'g';
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("notes URL is not HTTPS")
  {
    text.append("\nnotes=http://example.com/notes");
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("notes is present but empty")
  {
    text.append("\nnotes=");
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("a byte that is not printable ASCII")
  {
    text.append("\nnotes=https://example.com/caf\xc3\xa9");
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("a control character")
  {
    text.append("\nnotes=https://example.com/\t");
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("over the size limit")
  {
    text.insert(0, 4097 - text.size(), '\n');
  }

  const auto manifest = parse_manifest(text);
  REQUIRE_FALSE(manifest.has_value());
  CHECK(manifest.error() == std::errc::bad_message);
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("only explicit loopback manifests can use HTTP")
{
  constexpr std::string_view loopback = "windows-url=http://127.0.0.1:8080/update.exe\n";
  const auto text = manifest_text(product, version, loopback) +
                    "\nnotes=http://127.0.0.1:8080/notes\n";
  const auto rejected = parse_manifest(text);
  CHECK_FALSE(rejected.has_value());
  const auto allowed = parse_manifest(text, true);
  CHECK(allowed.has_value());

  for (const auto invalid : {"http://127.0.0.1.evil.com:8080/a", "http://127.0.0.1:1@evil.com/a",
                             "http://127.0.0.1:1\\evil.com/a", "http://127.0.0.1:65536/a"})
  {
    const auto url_line = std::string{"windows-url="} + invalid + '\n';
    const auto with_url = parse_manifest(manifest_text(product, version, url_line), true);
    CHECK_FALSE(with_url.has_value());
    const auto with_notes = parse_manifest(manifest_text() + "\nnotes=" + invalid, true);
    CHECK_FALSE(with_notes.has_value());
  }
}

// -------------------------------------------------------------------------------------------------
