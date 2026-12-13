#include <epm/vault/entry.hpp>

#include <epm/crypto/random.hpp>

using epm::vault::EntryId;

// ---------------------------------------------------------------------------------------------------------------------

auto epm::vault::new_entry_id() noexcept -> std::expected<EntryId, std::errc>
{
  EntryId id{};
  return epm::crypto::fill_random(id).transform([&id]() -> EntryId { return id; });
}

// ---------------------------------------------------------------------------------------------------------------------
