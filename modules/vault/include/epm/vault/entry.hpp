#pragma once

#include <epm/crypto/secret_text.hpp>

#include <array>
#include <chrono>
#include <cstddef>
#include <expected>
#include <string>
#include <system_error>

namespace epm::vault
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
