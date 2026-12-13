#include <epm/crypto/random.hpp>

#include <sodium.h>

// ---------------------------------------------------------------------------------------------------------------------

std::expected<void, std::errc> epm::crypto::fill_random(std::span<std::byte> output) noexcept
{
  if (sodium_init() < 0)
  {
    return std::unexpected(std::errc::state_not_recoverable);
  }

  randombytes_buf(output.data(), output.size());
  return {};
}

// ---------------------------------------------------------------------------------------------------------------------
