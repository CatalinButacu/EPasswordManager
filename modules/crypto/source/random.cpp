module;

#include <epm/contracts.hpp>

#include <sodium.h>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <system_error>

module epm.crypto;

// ---------------------------------------------------------------------------------------------------------------------

auto epm::crypto::fill_random(std::span<std::byte> output) noexcept -> std::expected<void, std::errc>
{
  if (sodium_init() < 0)
  {
    return std::unexpected(std::errc::state_not_recoverable);
  }

  randombytes_buf(output.data(), output.size());
  return {};
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::crypto::random_index(std::uint32_t upper) noexcept -> std::expected<std::uint32_t, std::errc>
{
  EPM_ASSERT(upper > 0);

  if (sodium_init() < 0)
  {
    return std::unexpected(std::errc::state_not_recoverable);
  }

  return randombytes_uniform(upper);
}

// ---------------------------------------------------------------------------------------------------------------------
