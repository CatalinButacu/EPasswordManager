// Release versions
module;

#include <array>
#include <charconv>
#include <expected>
#include <string_view>
#include <system_error>

module epm.update;

// -------------------------------------------------------------------------------------------------

namespace
{
  auto parse_component(std::string_view text, int& value) noexcept -> bool
  {
    if (text.empty())
    {
      return false;
    }

    const auto size = text.size();
    if (size > 4)
    {
      return false;
    }

    const auto first = text.front();
    if ((size > 1 && first == '0') || first < '0' || first > '9')
    {
      return false;
    }

    const auto* data = text.data();
    const auto* end = data + size;
    const auto result = std::from_chars(data, end, value);
    return result.ec == std::errc{} && result.ptr == end;
  }
}

// -------------------------------------------------------------------------------------------------

auto epm::update::parse_version(std::string_view text) noexcept -> std::expected<Version, std::errc>
{
  Version version;
  for (auto* component : std::array{&version.major, &version.minor})
  {
    const auto dot = text.find('.');
    if (dot == std::string_view::npos)
    {
      return std::unexpected(std::errc::invalid_argument);
    }

    const auto part = text.substr(0, dot);
    if (!parse_component(part, *component))
    {
      return std::unexpected(std::errc::invalid_argument);
    }

    text.remove_prefix(dot + 1);
  }

  if (!parse_component(text, version.patch))
  {
    return std::unexpected(std::errc::invalid_argument);
  }

  return version;
}

// -------------------------------------------------------------------------------------------------
