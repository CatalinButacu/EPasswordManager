#include <epm/crypto/init.hpp>

#include <sodium.h>

namespace epm::crypto
{
  bool initialize() noexcept
  {
    return sodium_init() >= 0;
  }
}
