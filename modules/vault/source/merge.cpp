module;

#include <chrono>
#include <cstddef>
#include <utility>
#include <vector>

module epm.vault;

// ---------------------------------------------------------------------------------------------------------------------

auto epm::vault::merge(const Vault& local, const Vault& remote) -> MergeResult
{
  std::vector<Entry> entries;
  const auto local_entries = local.entries();
  const auto remote_entries = remote.entries();
  entries.reserve(local_entries.size() + remote_entries.size());
  std::size_t from_remote = 0;

  for (const Entry& entry : local_entries)
  {
    const Entry* other = remote.find(entry.id);
    if (other != nullptr &&
        (other->changed > entry.changed || (other->changed == entry.changed && other->deleted && !entry.deleted)))
    {
      entries.push_back(*other);
      ++from_remote;
    }
    else
    {
      entries.push_back(entry);
    }
  }

  for (const Entry& entry : remote_entries)
  {
    if (local.find(entry.id) == nullptr)
    {
      entries.push_back(entry);
      ++from_remote;
    }
  }

  return {Vault{std::move(entries)}, from_remote};
}

// ---------------------------------------------------------------------------------------------------------------------
