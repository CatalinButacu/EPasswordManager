module;

#include <algorithm>
#include <array>
#include <string_view>

module epm.health;

import epm.crypto;
import :common;

using epm::crypto::SecretText;
using epm::health::MasterIssue;

// -------------------------------------------------------------------------------------------------

namespace
{
  auto is_common(std::string_view whole) -> bool
  {
    if (std::ranges::binary_search(epm::health::detail::common_passwords, whole))
    {
      return true;
    }

    const auto first = whole.find_first_of(epm::health::lower_letters);
    if (first == std::string_view::npos)
    {
      return true;
    }

    const auto last = whole.find_last_of(epm::health::lower_letters);
    const auto base = whole.substr(first, last - first + 1);
    const char initial = base.front();
    if (base.find_first_not_of(initial) == std::string_view::npos)
    {
      return true;
    }
    return std::ranges::binary_search(epm::health::detail::common_passwords, base);
  }
}

// -------------------------------------------------------------------------------------------------

auto epm::health::check_master(const SecretText& password) -> MasterIssue
{
  if (password.size() < min_master_length)
  {
    return MasterIssue::too_short;
  }
  if (estimate_bits(password) < min_master_bits)
  {
    return MasterIssue::too_weak;
  }

  SecretText lower(password);
  const auto to_lower = [](char c) -> char
  {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
  };

  const auto out = lower.begin();
  std::ranges::transform(lower, out, to_lower);
  return is_common(std::string_view{lower}) ? MasterIssue::common : MasterIssue::none;
}

// -------------------------------------------------------------------------------------------------
