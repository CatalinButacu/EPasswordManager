#include <algorithm>
#include <chrono>
#include <cstddef>
#include <span>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>

import epm.crypto;
import epm.health;
import epm.vault;

using epm::health::Finding;
using epm::health::Issue;
using epm::vault::Entry;
using epm::vault::EntryId;
using epm::vault::Timestamp;

// ---------------------------------------------------------------------------------------------------------------------

namespace
{
  const Timestamp now{std::chrono::sys_days{std::chrono::year{2026} / 12 / 14}};

  auto secret(std::string_view text) -> epm::crypto::SecretText
  {
    return {text.begin(), text.end()};
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto entry(std::byte id, std::string_view password, std::chrono::days age = std::chrono::days{1}) -> Entry
  {
    return Entry{.id = EntryId{id}, .password = secret(password), .changed = now - age};
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto has(std::span<const Finding> findings, std::byte id, Issue issue) -> bool
  {
    const auto match = [id, issue](const Finding& finding) -> bool
    {
      return finding.id[0] == id && finding.issue == issue;
    };
    return std::ranges::any_of(findings, match);
  }
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("estimate_bits grows with length and character sets")
{
  const double empty = epm::health::estimate_bits(secret(""));
  const double short_lower = epm::health::estimate_bits(secret("abc"));
  const double long_lower = epm::health::estimate_bits(secret("abcdef"));
  const double mixed = epm::health::estimate_bits(secret("abcDE1"));
  CHECK(empty == 0.0);
  CHECK(short_lower < long_lower);
  CHECK(long_lower < mixed);
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("report finds weak reused and old passwords")
{
  std::vector<Entry> entries;
  entries.push_back(entry(std::byte{1}, "short"));
  entries.push_back(entry(std::byte{2}, "Xq7#mP2!vL9@wR4$zT6&"));
  entries.push_back(entry(std::byte{3}, "Same-Strong-Pass-123!"));
  entries.push_back(entry(std::byte{4}, "Same-Strong-Pass-123!"));
  entries.push_back(entry(std::byte{5}, "Gk3$Lm8!Np2@Qr5#Ts9%", std::chrono::days{400}));

  const auto findings = epm::health::check(entries, now);
  CHECK(has(findings, std::byte{1}, Issue::weak));
  CHECK_FALSE(has(findings, std::byte{2}, Issue::weak));
  CHECK_FALSE(has(findings, std::byte{2}, Issue::reused));
  CHECK(has(findings, std::byte{3}, Issue::reused));
  CHECK(has(findings, std::byte{4}, Issue::reused));
  CHECK(has(findings, std::byte{5}, Issue::old));
  CHECK_FALSE(has(findings, std::byte{2}, Issue::old));
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("deleted entries are ignored")
{
  std::vector<Entry> entries;
  entries.push_back(entry(std::byte{1}, "short"));
  entries.back().deleted = true;
  CHECK(epm::health::check(entries, now).empty());
}

// ---------------------------------------------------------------------------------------------------------------------
