#include <epm/vault/vault.hpp>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <utility>

using epm::vault::Entry;
using epm::vault::EntryId;
using epm::vault::Timestamp;
using epm::vault::Vault;

// ---------------------------------------------------------------------------------------------------------------------

namespace
{
Timestamp now() noexcept
{
  return std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
}

// ---------------------------------------------------------------------------------------------------------------------

bool contains(std::string_view text, std::string_view part) noexcept
{
  const auto same = [](char a, char b)
  {
    return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
  };
  return part.empty() || !std::ranges::search(text, part, same).empty();
}
}

// ---------------------------------------------------------------------------------------------------------------------

std::expected<EntryId, std::errc> Vault::add(Entry entry)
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

std::expected<void, std::errc> Vault::update(Entry entry)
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

std::expected<void, std::errc> Vault::remove(const EntryId& id)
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

const Entry* Vault::find(const EntryId& id) const noexcept
{
  const auto found = std::ranges::find(entries_, id, &Entry::id);
  return found == entries_.end() ? nullptr : &*found;
}

// ---------------------------------------------------------------------------------------------------------------------

std::vector<const Entry*> Vault::search(std::string_view text) const
{
  std::vector<const Entry*> found;
  for (const Entry& entry : entries_)
  {
    if (!entry.deleted && (contains(entry.title, text) || contains(entry.username, text) || contains(entry.url, text)))
    {
      found.push_back(&entry);
    }
  }
  return found;
}

// ---------------------------------------------------------------------------------------------------------------------

std::span<const Entry> Vault::entries() const noexcept
{
  return entries_;
}

// ---------------------------------------------------------------------------------------------------------------------

Entry* Vault::find_live(const EntryId& id) noexcept
{
  const auto found = std::ranges::find(entries_, id, &Entry::id);
  return found == entries_.end() || found->deleted ? nullptr : &*found;
}

// ---------------------------------------------------------------------------------------------------------------------
