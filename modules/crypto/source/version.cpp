#include <epm/crypto/version.hpp>

std::string_view epm::crypto::version() noexcept
{
  return EPM_CRYPTO_VERSION;
}
