module;

#include <span>
#include <string>
#include <string_view>
#include <vector>

export module epm.vault:site;

import :entry;

// ---------------------------------------------------------------------------------------------------------------------

export namespace epm::vault
{
  inline namespace v0
  {
    [[nodiscard]] auto registrable_domain(std::string_view host) -> std::string;
    [[nodiscard]] auto match_site(std::span<const Entry> entries, std::string_view page_url)
        -> std::vector<const Entry*>;
  }
}
