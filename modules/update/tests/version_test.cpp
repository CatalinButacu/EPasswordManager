// Update versions
#include <compare>
#include <expected>
#include <initializer_list>
#include <string_view>
#include <system_error>

#include <catch2/catch_test_macros.hpp>

import epm.update;

using epm::update::parse_version;
using epm::update::Version;

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("parse a three-component version")
{
  const auto zero = parse_version("0.0.0");
  REQUIRE(zero.has_value());
  CHECK(*zero == Version{});

  const auto version = parse_version("9999.42.7");
  REQUIRE(version.has_value());
  const Version expected{9999, 42, 7};
  CHECK(*version == expected);
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("versions sort by major, minor and patch in order")
{
  const Version version{1, 2, 3};
  const Version newer_major{2, 0, 0};
  const Version newer_minor{1, 10, 0};
  const Version newer_patch{1, 2, 4};
  CHECK(version < newer_major);
  CHECK(version < newer_minor);
  CHECK(version < newer_patch);
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("parse_version rejects invalid forms")
{
  for (const std::string_view text :
       {"",       "1.2",    "1.2.3.4", ".2.3",   "1..3",   "1.2.",   "1.2.3.", "10000.2.3", "1.10000.3", "1.2.10000",
        "+1.2.3", "1.-0.3", " 1.2.3",  "1. 2.3", "1.2.3 ", "v1.2.3", "1.2.3x", "01.2.3",    "1.02.3",    "1.2.00"})
  {
    CAPTURE(text);
    CHECK(parse_version(text) == std::unexpected(std::errc::invalid_argument));
  }
}

// ---------------------------------------------------------------------------------------------------------------------
