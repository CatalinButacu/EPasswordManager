module;

#include <chrono>
#include <cstddef>
#include <span>
#include <utility>
#include <vector>

module epm.vault;

// -------------------------------------------------------------------------------------------------

namespace
{
  auto wins(const epm::vault::Entry& candidate, const epm::vault::Entry& current) -> bool
  {
    if (candidate.changed != current.changed)
    {
      return candidate.changed > current.changed;
    }
    if (candidate.deleted != current.deleted)
    {
      return candidate.deleted;
    }

    const auto encoded_candidate = epm::vault::encode(std::span{&candidate, 1});
    const auto encoded_current = epm::vault::encode(std::span{&current, 1});
    return encoded_candidate > encoded_current;
  }
}

// -------------------------------------------------------------------------------------------------

auto epm::vault::merge(const Vault& local, const Vault& remote) -> MergeResult
{
  std::vector<Entry> entries;
  const auto local_entries = local.entries();
  const auto remote_entries = remote.entries();
  const auto local_count = local_entries.size();
  entries.reserve(local_count + remote_entries.size());
  std::size_t from_remote = 0;

  for (const Entry& entry : local_entries)
  {
    const Entry* other = remote.find(entry.id);
    if (other != nullptr && wins(*other, entry))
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

// -------------------------------------------------------------------------------------------------
