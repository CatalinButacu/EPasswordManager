module;

#include <array>
#include <chrono>
#include <cstddef>
#include <expected>
#include <string>
#include <system_error>

export module epm.vault:entry;

import epm.crypto;

// ---------------------------------------------------------------------------------------------------------------------

export namespace epm::vault
{
  inline namespace v0
  {
    using EntryId = std::array<std::byte, 16>;
    using Timestamp = std::chrono::sys_seconds;

    struct Entry
    {
      EntryId id{};
      std::string title;
      std::string username;
      std::string url;
      epm::crypto::SecretText password;
      epm::crypto::SecretText notes;
      Timestamp created{};
      Timestamp changed{};
      bool deleted = false;
    };

    [[nodiscard]] auto new_entry_id() noexcept -> std::expected<EntryId, std::errc>;
  }
}

// ---------------------------------------------------------------------------------------------------------------------
