#include <epm/vault/entry.hpp>

#include <epm/crypto/random.hpp>

using epm::vault::EntryId;

// ---------------------------------------------------------------------------------------------------------------------

std::expected<EntryId, std::errc> epm::vault::new_entry_id() noexcept
{
  EntryId id{};
  return epm::crypto::fill_random(id).transform([&id] { return id; });
}

// ---------------------------------------------------------------------------------------------------------------------
