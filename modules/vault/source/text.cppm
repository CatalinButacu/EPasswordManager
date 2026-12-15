module;

#include <algorithm>
#include <cctype>
#include <string_view>

module epm.vault:text;

// ---------------------------------------------------------------------------------------------------------------------

namespace epm::vault::detail
{
  inline auto contains(std::string_view text, std::string_view part) noexcept -> bool
  {
    if (part.empty())
    {
      return true;
    }

    const auto same = [](char a, char b) -> bool
    {
      const int left = std::tolower(static_cast<unsigned char>(a));
      const int right = std::tolower(static_cast<unsigned char>(b));
      return left == right;
    };
    const auto match = std::ranges::search(text, part, same);
    return !match.empty();
  }
}

// ---------------------------------------------------------------------------------------------------------------------
