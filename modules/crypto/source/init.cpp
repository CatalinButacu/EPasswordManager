module;

#include <sodium.h>

#include <cstddef>
#include <expected>
#include <span>
#include <system_error>

module epm.crypto;

// ---------------------------------------------------------------------------------------------------------------------

auto epm::crypto::initialize() noexcept -> bool
{
  return sodium_init() >= 0;
}

// ---------------------------------------------------------------------------------------------------------------------
