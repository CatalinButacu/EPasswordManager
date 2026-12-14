module;

#include <cstdint>
#include <expected>
#include <string_view>
#include <system_error>

module epm.health;

import epm.crypto;
import :wordlist;

using epm::crypto::SecretText;
using epm::health::PassphraseRules;

// ---------------------------------------------------------------------------------------------------------------------

auto epm::health::generate_passphrase(PassphraseRules rules) -> std::expected<SecretText, std::errc>
{
  if (!is_valid(rules))
  {
    return std::unexpected(std::errc::invalid_argument);
  }

  const auto word_count = static_cast<std::uint32_t>(detail::words.size());
  SecretText phrase;
  for (std::uint32_t index = 0; index < rules.words; ++index)
  {
    const auto choice = epm::crypto::random_index(word_count);
    if (!choice)
    {
      return std::unexpected(choice.error());
    }
    if (index > 0)
    {
      phrase.push_back(rules.separator);
    }
    const std::string_view word = detail::words[*choice];
    phrase.insert(phrase.end(), word.begin(), word.end());
  }
  return phrase;
}

// ---------------------------------------------------------------------------------------------------------------------
