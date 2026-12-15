module;

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstddef>
#include <expected>
#include <span>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

module epm.vault;

import epm.crypto;
import :text;

using epm::vault::Entry;
using epm::vault::EntryId;
using epm::vault::Timestamp;
using epm::vault::Vault;
using epm::vault::detail::contains;

// ---------------------------------------------------------------------------------------------------------------------

namespace
{
  auto now() noexcept -> Timestamp
  {
    return std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
  }
}

// ---------------------------------------------------------------------------------------------------------------------

Vault::Vault(std::vector<Entry> entries) noexcept : entries_{std::move(entries)}
{
}

// ---------------------------------------------------------------------------------------------------------------------

auto Vault::add(Entry entry) -> std::expected<EntryId, std::errc>
{
  auto id = new_entry_id();
  if (!id)
  {
    return id;
  }

  entry.id = *id;
  entry.created = entry.changed = now();
  entry.deleted = false;
  entries_.push_back(std::move(entry));
  return id;
}

// ---------------------------------------------------------------------------------------------------------------------

auto Vault::update(Entry entry) -> std::expected<void, std::errc>
{
  Entry* stored = find_live(entry.id);
  if (stored == nullptr)
  {
    return std::unexpected(std::errc::invalid_argument);
  }

  entry.created = stored->created;
  entry.changed = now();
  *stored = std::move(entry);
  return {};
}

// ---------------------------------------------------------------------------------------------------------------------

auto Vault::remove(const EntryId& id) -> std::expected<void, std::errc>
{
  Entry* stored = find_live(id);
  if (stored == nullptr)
  {
    return std::unexpected(std::errc::invalid_argument);
  }

  *stored = Entry{.id = id, .created = stored->created, .changed = now(), .deleted = true};
  return {};
}

// ---------------------------------------------------------------------------------------------------------------------

auto Vault::find(const EntryId& id) const noexcept -> const Entry*
{
  const auto found = std::ranges::find(entries_, id, &Entry::id);
  return found == entries_.end() ? nullptr : &*found;
}

// ---------------------------------------------------------------------------------------------------------------------

auto Vault::search(std::string_view text) const -> std::vector<const Entry*>
{
  std::vector<const Entry*> found;
  for (const Entry& entry : entries_)
  {
    if (entry.deleted)
    {
      continue;
    }

    const bool in_title = contains(entry.title, text);
    const bool in_username = contains(entry.username, text);
    const bool in_url = contains(entry.url, text);
    if (in_title || in_username || in_url)
    {
      found.push_back(&entry);
    }
  }
  return found;
}

// ---------------------------------------------------------------------------------------------------------------------

auto Vault::entries() const noexcept -> std::span<const Entry>
{
  return entries_;
}

// ---------------------------------------------------------------------------------------------------------------------

auto Vault::find_live(const EntryId& id) noexcept -> Entry*
{
  const auto found = std::ranges::find(entries_, id, &Entry::id);
  return found == entries_.end() || found->deleted ? nullptr : &*found;
}

// ---------------------------------------------------------------------------------------------------------------------
