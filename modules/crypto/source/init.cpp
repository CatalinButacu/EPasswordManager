#include <epm/crypto/init.hpp>

#include <sodium.h>

bool epm::crypto::initialize() noexcept
{
  return sodium_init() >= 0;
}
