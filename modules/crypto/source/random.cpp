#include <epm/crypto/random.hpp>

#include <sodium.h>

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
