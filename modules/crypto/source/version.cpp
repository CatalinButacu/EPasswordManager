#include <epm/crypto/version.hpp>

namespace epm::crypto
{
  std::string_view version() noexcept
  {
    return EPM_CRYPTO_VERSION;
  }
}
