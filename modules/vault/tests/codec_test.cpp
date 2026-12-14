#include <cstddef>
#include <expected>
#include <span>
#include <string_view>
#include <system_error>
#include <vector>

#include <catch2/catch_test_macros.hpp>

import epm.crypto;
import epm.vault;

using epm::vault::decode;
using epm::vault::encode;
using epm::vault::Entry;

// ---------------------------------------------------------------------------------------------------------------------

namespace
{
  auto secret(std::string_view text) -> epm::crypto::SecretText
  {
    return {text.begin(), text.end()};
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto sample() -> std::vector<Entry>
  {
    std::vector<Entry> entries;
    entries.push_back(
        Entry{.title = "Bank", .username = "me", .url = "https://bank.example", .password = secret("pw")});
    entries.push_back(Entry{.title = "Mail", .notes = secret("pin 1234"), .deleted = true});
    return entries;
  }
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("encode then decode gives the same entries")
{
  const auto entries = sample();
  const auto bytes = encode(entries);
  const auto decoded = decode(bytes);
  REQUIRE(decoded.has_value());
  REQUIRE(decoded->size() == 2);

  const Entry& bank = decoded->at(0);
  const Entry& mail = decoded->at(1);
  CHECK(bank.title == "Bank");
  CHECK(bank.username == "me");
  CHECK(bank.url == "https://bank.example");
  CHECK(bank.password == secret("pw"));
  CHECK(mail.notes == secret("pin 1234"));
  CHECK(mail.deleted);
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("empty vault encodes to a count only")
{
  const auto bytes = encode({});
  CHECK(bytes.size() == 4);
  const auto decoded = decode(bytes);
  REQUIRE(decoded.has_value());
  CHECK(decoded->empty());
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("decode rejects broken data")
{
  const auto entries = sample();
  const auto bytes = encode(entries);
  const std::span<const std::byte> all{bytes};
  const auto bad_message = std::unexpected(std::errc::bad_message);

  CHECK(decode(all.first(all.size() - 1)) == bad_message);
  CHECK(decode(all.first(3)) == bad_message);

  auto extra = bytes;
  extra.push_back(std::byte{0});
  CHECK(decode(extra) == bad_message);
}

// ---------------------------------------------------------------------------------------------------------------------
