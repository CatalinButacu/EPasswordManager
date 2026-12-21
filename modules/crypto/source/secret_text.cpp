module;

#include <epm/contracts.hpp>

#include <sodium.h>

#include <cstddef>
#include <expected>
#include <span>
#include <system_error>

module epm.crypto;

// ---------------------------------------------------------------------------------------------------------------------

auto epm::crypto::wipe(void* data, std::size_t size) noexcept -> void
{
  EPM_ASSERT(data != nullptr || size == 0);

  sodium_memzero(data, size);
}

// ---------------------------------------------------------------------------------------------------------------------
