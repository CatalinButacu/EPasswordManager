module;

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

module epm.vault;

import epm.crypto;
import :bytes;

using epm::crypto::SecretBytes;
using epm::crypto::SecretText;
using epm::vault::Entry;
using epm::vault::Timestamp;
using epm::vault::detail::put;
using epm::vault::detail::put_text;
using epm::vault::detail::Reader;

// -------------------------------------------------------------------------------------------------

namespace
{
  auto read_entry(Reader& reader) -> std::expected<Entry, std::errc>
  {
    Entry entry;
    const auto id = reader.take(entry.id.size());
    const auto created = reader.get<std::int64_t>();
    const auto changed = reader.get<std::int64_t>();
    const auto deleted = reader.get<std::uint8_t>();

    auto title = reader.get_text<std::string>();
    auto username = reader.get_text<std::string>();
    auto url = reader.get_text<std::string>();
    auto password = reader.get_text<SecretText>();
    auto notes = reader.get_text<SecretText>();
    if (!id || !created || !changed || !deleted || !title || !username || !url || !password ||
        !notes)
    {
      return std::unexpected(std::errc::bad_message);
    }

    std::ranges::copy(*id, entry.id.begin());
    entry.created = Timestamp{std::chrono::seconds{*created}};
    entry.changed = Timestamp{std::chrono::seconds{*changed}};
    entry.deleted = *deleted != 0;

    entry.title = std::move(*title);
    entry.username = std::move(*username);
    entry.url = std::move(*url);
    entry.password = std::move(*password);
    entry.notes = std::move(*notes);
    return entry;
  }
}

// -------------------------------------------------------------------------------------------------

auto epm::vault::encode(std::span<const Entry> entries) -> SecretBytes
{
  SecretBytes out;
  put(out, static_cast<std::uint32_t>(entries.size()));
  for (const Entry& entry : entries)
  {
    const auto created_since_epoch = entry.created.time_since_epoch();
    const std::int64_t created = created_since_epoch.count();
    const auto changed_since_epoch = entry.changed.time_since_epoch();
    const std::int64_t changed = changed_since_epoch.count();

    out.insert(out.end(), entry.id.begin(), entry.id.end());
    put(out, created);
    put(out, changed);
    put(out, static_cast<std::uint8_t>(entry.deleted));

    put_text(out, entry.title);
    put_text(out, entry.username);
    put_text(out, entry.url);
    put_text(out, entry.password);
    put_text(out, entry.notes);
  }
  return out;
}

// -------------------------------------------------------------------------------------------------

auto epm::vault::decode(std::span<const std::byte> data)
    -> std::expected<std::vector<Entry>, std::errc>
{
  Reader reader{data};
  const auto count = reader.get<std::uint32_t>();
  if (!count)
  {
    return std::unexpected(count.error());
  }

  std::vector<Entry> entries;
  for (std::uint32_t index = 0; index < *count; ++index)
  {
    auto entry = read_entry(reader);
    if (!entry)
    {
      return std::unexpected(entry.error());
    }
    entries.push_back(std::move(*entry));
  }

  if (!reader.done())
  {
    return std::unexpected(std::errc::bad_message);
  }
  return entries;
}

// -------------------------------------------------------------------------------------------------
