module;

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <span>
#include <string_view>
#include <unordered_map>
#include <vector>

module epm.health;

import epm.crypto;
import epm.vault;

using epm::crypto::SecretText;
using epm::health::Finding;
using epm::health::Issue;
using epm::health::ReportRules;
using epm::vault::Entry;

// -------------------------------------------------------------------------------------------------

namespace
{
  using PasswordUses = std::unordered_map<std::string_view, std::size_t>;

  auto contains_any(const SecretText& text, std::string_view set) noexcept -> bool
  {
    const auto in_set = [set](char c) -> bool
    {
      return set.find(c) != std::string_view::npos;
    };
    return std::ranges::any_of(text, in_set);
  }

  // -----------------------------------------------------------------------------------------------

  auto view_of(const SecretText& text) noexcept -> std::string_view
  {
    return {text.data(), text.size()};
  }

  // -----------------------------------------------------------------------------------------------

  auto add_password_findings(const Entry& entry, double min_bits, PasswordUses& uses,
                             std::vector<Finding>& findings) -> void
  {
    const double bits = epm::health::estimate_bits(entry.password);
    if (bits < min_bits)
    {
      findings.push_back(Finding{.id = entry.id, .issue = Issue::weak});
    }

    const std::size_t count = uses[view_of(entry.password)];
    if (count > 1)
    {
      findings.push_back(Finding{.id = entry.id, .issue = Issue::reused});
    }
  }
}

// -------------------------------------------------------------------------------------------------

auto epm::health::estimate_bits(const SecretText& password) noexcept -> double
{
  constexpr std::array sets{lower_letters, upper_letters, digit_characters, symbol_characters};
  std::size_t pool = 0;
  for (const std::string_view set : sets)
  {
    if (contains_any(password, set))
    {
      pool += set.size();
    }
  }

  if (pool == 0)
  {
    return 0.0;
  }
  const double bits_per_character = std::log2(static_cast<double>(pool));
  return bits_per_character * static_cast<double>(password.size());
}

// -------------------------------------------------------------------------------------------------

auto epm::health::check(std::span<const Entry> entries, epm::vault::Timestamp now,
                        ReportRules rules) -> std::vector<Finding>
{
  PasswordUses uses;
  for (const Entry& entry : entries)
  {
    if (!entry.deleted && !entry.password.empty())
    {
      ++uses[view_of(entry.password)];
    }
  }

  std::vector<Finding> findings;
  for (const Entry& entry : entries)
  {
    if (entry.deleted)
    {
      continue;
    }
    if (!entry.password.empty())
    {
      add_password_findings(entry, rules.min_bits, uses, findings);
    }

    const auto age = now - entry.changed;
    if (age > rules.max_age)
    {
      findings.push_back(Finding{.id = entry.id, .issue = Issue::old});
    }
  }
  return findings;
}

// -------------------------------------------------------------------------------------------------
