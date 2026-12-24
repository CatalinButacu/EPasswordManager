module;

#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

module epm.health;

import epm.crypto;

using epm::crypto::SecretText;
using epm::health::PasswordRules;

// -------------------------------------------------------------------------------------------------

namespace
{
  auto pick(std::string_view set) noexcept -> std::expected<char, std::errc>
  {
    const auto index = epm::crypto::random_index(static_cast<std::uint32_t>(set.size()));
    return index.transform([set](std::uint32_t value) -> char { return set[value]; });
  }

  // -----------------------------------------------------------------------------------------------

  auto chosen_sets(PasswordRules rules) -> std::vector<std::string_view>
  {
    std::vector<std::string_view> sets;
    if (rules.lower)
    {
      sets.push_back(epm::health::lower_letters);
    }
    if (rules.upper)
    {
      sets.push_back(epm::health::upper_letters);
    }

    if (rules.digits)
    {
      sets.push_back(epm::health::digit_characters);
    }
    if (rules.symbols)
    {
      sets.push_back(epm::health::symbol_characters);
    }
    return sets;
  }

  // -----------------------------------------------------------------------------------------------

  auto append_random(SecretText& password, std::string_view set) -> std::expected<void, std::errc>
  {
    const auto character = pick(set);
    if (!character)
    {
      return std::unexpected(character.error());
    }
    password.push_back(*character);
    return {};
  }

  // -----------------------------------------------------------------------------------------------

  auto shuffle(SecretText& text) noexcept -> std::expected<void, std::errc>
  {
    for (std::size_t index = text.size(); index > 1; --index)
    {
      const auto other = epm::crypto::random_index(static_cast<std::uint32_t>(index));
      if (!other)
      {
        return std::unexpected(other.error());
      }
      std::swap(text[index - 1], text[*other]);
    }
    return {};
  }
}

// -------------------------------------------------------------------------------------------------

auto epm::health::generate_password(PasswordRules rules) -> std::expected<SecretText, std::errc>
{
  if (!is_valid(rules))
  {
    return std::unexpected(std::errc::invalid_argument);
  }

  const auto sets = chosen_sets(rules);
  std::string alphabet;
  for (const std::string_view set : sets)
  {
    alphabet += set;
  }

  SecretText password;
  password.reserve(rules.length);
  for (const std::string_view set : sets)
  {
    if (const auto appended = append_random(password, set); !appended)
    {
      return std::unexpected(appended.error());
    }
  }

  while (password.size() < rules.length)
  {
    if (const auto appended = append_random(password, alphabet); !appended)
    {
      return std::unexpected(appended.error());
    }
  }

  const auto shuffled = shuffle(password);
  if (!shuffled)
  {
    return std::unexpected(shuffled.error());
  }
  return password;
}

// -------------------------------------------------------------------------------------------------
