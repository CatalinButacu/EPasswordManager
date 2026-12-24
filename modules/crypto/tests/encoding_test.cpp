#include <algorithm>
#include <array>
#include <cstddef>
#include <span>
#include <string_view>
#include <system_error>

#include <catch2/catch_test_macros.hpp>

import epm.crypto;

TEST_CASE("hex encoding uses lowercase and preserves leading zeroes")
{
  constexpr std::array bytes{std::byte{0x00}, std::byte{0xff}, std::byte{0x1a}};
  CHECK(epm::crypto::to_hex(bytes) == "00ff1a");
}

// -------------------------------------------------------------------------------------------------

namespace
{
  struct Vector
  {
    std::string_view plain;
    std::string_view encoded;
  };

  constexpr Vector base64_vectors[] = {
      {"", ""},
      {"f", "Zg=="},
      {"fo", "Zm8="},
      {"foo", "Zm9v"},
      {"foob", "Zm9vYg=="},
      {"fooba", "Zm9vYmE="},
      {"foobar", "Zm9vYmFy"},
  };
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("base64 encoding and decoding match RFC 4648")
{
  for (const auto& [plain, encoded] : base64_vectors)
  {
    CAPTURE(plain, encoded);
    const auto bytes = std::as_bytes(std::span(plain));
    CHECK(epm::crypto::to_base64(bytes) == encoded);
    const auto decoded = epm::crypto::from_base64(encoded);
    REQUIRE(decoded.has_value());
    CHECK(std::ranges::equal(*decoded, bytes));
  }
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("base64 decoding rejects invalid characters and missing padding")
{
  for (const auto text : {"@@@", "Zm8@", "Zg"})
  {
    CAPTURE(text);
    const auto decoded = epm::crypto::from_base64(text);
    REQUIRE_FALSE(decoded.has_value());
    CHECK(decoded.error() == std::errc::invalid_argument);
  }
}
