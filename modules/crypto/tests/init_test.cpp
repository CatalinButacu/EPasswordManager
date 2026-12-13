#include <epm/crypto/init.hpp>

// ---------------------------------------------------------------------------------------------------------------------

auto main() -> int
{
  const bool first = epm::crypto::initialize();
  const bool second = epm::crypto::initialize();
  return first && second ? 0 : 1;
}

// ---------------------------------------------------------------------------------------------------------------------
