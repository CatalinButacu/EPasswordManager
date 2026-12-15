module;

#include <span>
#include <string_view>
#include <vector>

export module epm.vault:match;

import :entry;

// ---------------------------------------------------------------------------------------------------------------------

export namespace epm::vault
{
  inline namespace v0
  {
    [[nodiscard]] constexpr auto host_of(std::string_view url) noexcept -> std::string_view;
    [[nodiscard]] auto match_window(std::span<const Entry> entries, std::string_view window_title)
        -> std::vector<const Entry*>;
  }
}

// ---------------------------------------------------------------------------------------------------------------------

constexpr auto epm::vault::host_of(std::string_view url) noexcept -> std::string_view
{
  const auto scheme = url.find("://");
  if (scheme != std::string_view::npos)
  {
    url.remove_prefix(scheme + 3);
  }
  const auto end = url.find_first_of("/:?#");
  if (end != std::string_view::npos)
  {
    url = url.substr(0, end);
  }
  if (url.starts_with("www."))
  {
    url.remove_prefix(4);
  }
  return url;
}

// ---------------------------------------------------------------------------------------------------------------------
