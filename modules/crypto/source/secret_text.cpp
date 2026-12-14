module;

#include <sodium.h>

#include <cstddef>
#include <expected>
#include <span>
#include <system_error>

module epm.crypto;

// ---------------------------------------------------------------------------------------------------------------------

void epm::crypto::wipe(void* data, std::size_t size) noexcept
{
  sodium_memzero(data, size);
}

// ---------------------------------------------------------------------------------------------------------------------
