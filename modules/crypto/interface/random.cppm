module;

#include <epm/contracts.hpp>

#include <cstddef>
#include <cstdint>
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
    [[nodiscard]] auto random_index(std::uint32_t upper) noexcept
        -> std::expected<std::uint32_t, std::errc> EPM_PRE(upper > 0);
  }
}

// ---------------------------------------------------------------------------------------------------------------------
