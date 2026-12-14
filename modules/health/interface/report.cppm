module;

#include <chrono>
#include <cstdint>
#include <span>
#include <vector>

export module epm.health:report;

import epm.crypto;
import epm.vault;

// ---------------------------------------------------------------------------------------------------------------------

export namespace epm::health
{
  inline namespace v0
  {
    enum class Issue : std::uint8_t
    {
      weak,
      reused,
      old,
    };

    struct Finding
    {
      epm::vault::EntryId id{};
      Issue issue{};
    };

    struct ReportRules
    {
      double min_bits = 60.0;
      std::chrono::days max_age{365};
    };

    [[nodiscard]] auto estimate_bits(const epm::crypto::SecretText& password) noexcept -> double;
    [[nodiscard]] auto check(std::span<const epm::vault::Entry> entries, epm::vault::Timestamp now,
                             ReportRules rules = {}) -> std::vector<Finding>;
  }
}

// ---------------------------------------------------------------------------------------------------------------------
