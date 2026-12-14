module;

#include <cstdint>
#include <expected>
#include <string_view>
#include <system_error>

export module epm.health:generator;

import epm.crypto;

// ---------------------------------------------------------------------------------------------------------------------

export namespace epm::health
{
  inline namespace v0
  {
    inline constexpr std::string_view lower_letters = "abcdefghijklmnopqrstuvwxyz";
    inline constexpr std::string_view upper_letters = "ABCDEFGHIJKLMNOPQRSTUVWXYZ";
    inline constexpr std::string_view digit_characters = "0123456789";
    inline constexpr std::string_view symbol_characters = "!#$%&()*+,-./:;<=>?@[]^_{|}~";
    inline constexpr std::uint32_t max_password_length = 1024;

    struct PasswordRules
    {
      std::uint32_t length = 20;
      bool lower = true;
      bool upper = true;
      bool digits = true;
      bool symbols = true;
    };

    [[nodiscard]] constexpr auto set_count(PasswordRules rules) noexcept -> std::uint32_t;
    [[nodiscard]] constexpr auto is_valid(PasswordRules rules) noexcept -> bool;
    [[nodiscard]] auto generate_password(PasswordRules rules = {}) -> std::expected<epm::crypto::SecretText, std::errc>;
  }
}

// ---------------------------------------------------------------------------------------------------------------------

constexpr auto epm::health::set_count(PasswordRules rules) noexcept -> std::uint32_t
{
  return std::uint32_t{rules.lower} + std::uint32_t{rules.upper} + std::uint32_t{rules.digits} +
         std::uint32_t{rules.symbols};
}

// ---------------------------------------------------------------------------------------------------------------------

constexpr auto epm::health::is_valid(PasswordRules rules) noexcept -> bool
{
  const std::uint32_t sets = set_count(rules);
  return sets > 0 && rules.length >= sets && rules.length <= max_password_length;
}

// ---------------------------------------------------------------------------------------------------------------------
