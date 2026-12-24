module;

#include <cstddef>
#include <expected>
#include <span>
#include <system_error>

module epm.vault;

import epm.crypto;

using epm::vault::EntryId;

// -------------------------------------------------------------------------------------------------

auto epm::vault::new_entry_id() noexcept -> std::expected<EntryId, std::errc>
{
  EntryId id{};
  const auto filled = epm::crypto::fill_random(id);
  return filled.transform([&id]() -> EntryId { return id; });
}

// -------------------------------------------------------------------------------------------------
