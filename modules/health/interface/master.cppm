module;

#include <cstddef>

export module epm.health:master;

import epm.crypto;

// ---------------------------------------------------------------------------------------------------------------------

export namespace epm::health
{
  inline namespace v0
  {
    enum class MasterIssue
    {
      none,
      too_short,
      too_weak,
      common,
    };

    inline constexpr std::size_t min_master_length = 12;
    inline constexpr double min_master_bits = 60.0;

    [[nodiscard]] auto check_master(const epm::crypto::SecretText& password) -> MasterIssue;
  }
}

// ---------------------------------------------------------------------------------------------------------------------
