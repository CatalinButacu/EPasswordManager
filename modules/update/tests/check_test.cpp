// Signed update manifest checks
#include <array>
#include <compare>
#include <cstddef>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>

#include <catch2/catch_test_macros.hpp>

import epm.crypto;
import epm.update;

using epm::crypto::make_sign_keys;
using epm::crypto::sign;
using epm::update::check;
using epm::update::Platform;
using epm::update::Version;

// -------------------------------------------------------------------------------------------------

namespace
{
  constexpr std::string_view manifest_text =
      "product=EPasswordManager\r\n"
      "version=2.1.0\r\n"
      "windows-url=https://example.com/update.exe\r\n"
      "windows-sha256=0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\r\n"
      "windows-size=100\r\n";

  constexpr Version release{2, 1, 0};

  // -----------------------------------------------------------------------------------------------

  auto as_bytes(std::string_view text) noexcept -> std::span<const std::byte>
  {
    return std::as_bytes(std::span{text.data(), text.size()});
  }
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("a valid signed manifest offers only a newer update")
{
  const auto keys = make_sign_keys();
  REQUIRE(keys.has_value());
  const auto manifest = as_bytes(manifest_text);
  const auto signature = sign(keys->secret.bytes(), manifest);
  REQUIRE(signature.has_value());

  SECTION("the manifest is newer")
  {
    const auto result = check(manifest, *signature, keys->public_key, {2, 0, 0}, Platform::windows);
    REQUIRE(result.has_value());
    REQUIRE(result->has_value());
    CHECK((*result)->version == release);
    CHECK((*result)->url == "https://example.com/update.exe");
    CHECK((*result)->size == 100);
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("a newer manifest without a package for this platform")
  {
    const auto result =
        check(manifest, *signature, keys->public_key, {2, 0, 0}, Platform::android);
    REQUIRE(result.has_value());
    CHECK_FALSE(result->has_value());
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("the Android package is selected from a manifest with both platforms")
  {
    const auto both = std::string{manifest_text} +
                      "android-url=https://example.com/update.apk\n"
                      "android-sha256="
                      "abcdef0123456789abcdef0123456789abcdef0123456789abcdef0123456789\n"
                      "android-size=1\n"
                      "notes=https://example.com/notes\n";

    const auto data = as_bytes(both);
    const auto signed_both = sign(keys->secret.bytes(), data);
    REQUIRE(signed_both.has_value());

    const auto result = check(data, *signed_both, keys->public_key, {}, Platform::android);
    REQUIRE(result.has_value());
    REQUIRE(result->has_value());
    CHECK((*result)->url == "https://example.com/update.apk");

    CHECK((*result)->sha256 == "abcdef0123456789abcdef0123456789abcdef0123456789abcdef0123456789");
    CHECK((*result)->size == 1);
    CHECK((*result)->notes == "https://example.com/notes");
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("the manifest is the same version")
  {
    const auto result = check(manifest, *signature, keys->public_key, release, Platform::windows);
    REQUIRE(result.has_value());
    CHECK_FALSE(result->has_value());
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("the manifest is older")
  {
    const auto result = check(manifest, *signature, keys->public_key, {2, 1, 1}, Platform::windows);
    REQUIRE(result.has_value());
    CHECK_FALSE(result->has_value());
  }
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("check rejects an untrusted or malformed manifest")
{
  const auto keys = make_sign_keys();
  REQUIRE(keys.has_value());
  const auto manifest = as_bytes(manifest_text);
  const auto signature = sign(keys->secret.bytes(), manifest);
  REQUIRE(signature.has_value());
  const auto bad_message = std::unexpected(std::errc::bad_message);

  SECTION("tampered manifest still parses but its raw bytes changed")
  {
    const auto changed = manifest.first(manifest.size() - 1);
    CHECK(check(changed, *signature, keys->public_key, {}, Platform::windows) == bad_message);
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("wrong public key")
  {
    const auto other_keys = make_sign_keys();
    REQUIRE(other_keys.has_value());
    const auto result = check(manifest, *signature, other_keys->public_key, {}, Platform::windows);
    CHECK(result == bad_message);
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("short signature")
  {
    const auto short_signature = std::span{*signature}.first(signature->size() - 1);
    CHECK(check(manifest, short_signature, keys->public_key, {}, Platform::windows) == bad_message);
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("correctly signed but malformed")
  {
    const auto malformed = as_bytes("product=EPasswordManager\nversion=2.1.0\n");
    const auto malformed_signature = sign(keys->secret.bytes(), malformed);
    REQUIRE(malformed_signature.has_value());
    const auto result = check(malformed, *malformed_signature, keys->public_key, {},
                              Platform::windows);
    CHECK(result == bad_message);
  }
}

// -------------------------------------------------------------------------------------------------
