module;

#include <span>
#include <string_view>
#include <vector>

module epm.vault;

import :text;

using epm::vault::Entry;

// ---------------------------------------------------------------------------------------------------------------------

auto epm::vault::match_window(std::span<const Entry> entries, std::string_view window_title)
    -> std::vector<const Entry*>
{
  std::vector<const Entry*> found;
  for (const Entry& entry : entries)
  {
    if (entry.deleted)
    {
      continue;
    }

    const std::string_view host = host_of(entry.url);
    bool matched = false;
    if (!entry.title.empty())
    {
      matched = detail::contains(window_title, entry.title);
    }
    if (!matched && !host.empty())
    {
      matched = detail::contains(window_title, host);
    }
    if (matched)
    {
      found.push_back(&entry);
    }
  }
  return found;
}

// ---------------------------------------------------------------------------------------------------------------------
