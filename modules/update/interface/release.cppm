// Release versions
module;

#include <compare>
#include <expected>
#include <string_view>
#include <system_error>

export module epm.update:release;

// ---------------------------------------------------------------------------------------------------------------------

export namespace epm::update
{
  inline namespace v0
  {
    struct Version
    {
      int major = 0;
      int minor = 0;
      int patch = 0;

      auto operator<=>(const Version&) const = default;
    };

    [[nodiscard]] auto parse_version(std::string_view text) noexcept -> std::expected<Version, std::errc>;
  }
}

// ---------------------------------------------------------------------------------------------------------------------
