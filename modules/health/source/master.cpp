module;

#include <algorithm>
#include <string_view>

module epm.health;

import epm.crypto;
import :common;

using epm::crypto::SecretText;
using epm::health::MasterIssue;

// ---------------------------------------------------------------------------------------------------------------------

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
  const std::string_view whole{lower};
  if (std::ranges::binary_search(detail::common_passwords, whole))
  {
    return MasterIssue::common;
  }

  const auto first = whole.find_first_of(lower_letters);
  if (first == std::string_view::npos)
  {
    return MasterIssue::common;
  }
  const auto last = whole.find_last_of(lower_letters);
  const auto base = whole.substr(first, last - first + 1);
  const char initial = base.front();
  if (base.find_first_not_of(initial) == std::string_view::npos)
  {
    return MasterIssue::common;
  }
  if (std::ranges::binary_search(detail::common_passwords, base))
  {
    return MasterIssue::common;
  }

  return MasterIssue::none;
}

// ---------------------------------------------------------------------------------------------------------------------
