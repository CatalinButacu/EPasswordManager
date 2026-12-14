module;

#include <cstddef>
#include <expected>
#include <span>
#include <system_error>

export module epm.crypto:random;

// ---------------------------------------------------------------------------------------------------------------------

export namespace epm::crypto
{
  inline namespace v0
  {
    [[nodiscard]] auto fill_random(std::span<std::byte> output) noexcept -> std::expected<void, std::errc>;
  }
}

// ---------------------------------------------------------------------------------------------------------------------
