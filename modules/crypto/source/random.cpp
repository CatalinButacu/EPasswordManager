module;

#include <sodium.h>

#include <cstddef>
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
