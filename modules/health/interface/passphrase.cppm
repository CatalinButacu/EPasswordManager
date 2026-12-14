module;

#include <cstdint>
#include <expected>
#include <system_error>

export module epm.health:passphrase;

import epm.crypto;

// ---------------------------------------------------------------------------------------------------------------------

export namespace epm::health
{
  inline namespace v0
  {
    inline constexpr std::uint32_t max_passphrase_words = 64;

    struct PassphraseRules
    {
      std::uint32_t words = 6;
      char separator = '-';
    };

    [[nodiscard]] constexpr auto is_valid(PassphraseRules rules) noexcept -> bool
    {
      return rules.words > 0 && rules.words <= max_passphrase_words;
    }

    [[nodiscard]] auto generate_passphrase(PassphraseRules rules = {})
        -> std::expected<epm::crypto::SecretText, std::errc>;
  }
}

// ---------------------------------------------------------------------------------------------------------------------
