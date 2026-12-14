// KDF: Key Derivation Function
module;

#include <sodium.h>

#include <cstddef>
#include <expected>
#include <span>
#include <system_error>

module epm.crypto;

using epm::crypto::KdfCost;
using epm::crypto::SecretBuffer;

static_assert(epm::crypto::salt_size == crypto_pwhash_SALTBYTES);
static_assert(epm::crypto::kdf_min_passes == crypto_pwhash_OPSLIMIT_MIN);
static_assert(epm::crypto::kdf_min_memory_kib * 1024ULL == crypto_pwhash_MEMLIMIT_MIN);
static_assert(epm::crypto::kdf_interactive.passes == crypto_pwhash_OPSLIMIT_INTERACTIVE);
static_assert(epm::crypto::kdf_interactive.memory_kib * 1024ULL == crypto_pwhash_MEMLIMIT_INTERACTIVE);
static_assert(epm::crypto::kdf_moderate.passes == crypto_pwhash_OPSLIMIT_MODERATE);
static_assert(epm::crypto::kdf_moderate.memory_kib * 1024ULL == crypto_pwhash_MEMLIMIT_MODERATE);

// ---------------------------------------------------------------------------------------------------------------------

auto epm::crypto::derive_key(std::span<const std::byte> password, std::span<const std::byte, salt_size> salt,
                             KdfCost cost) noexcept -> std::expected<SecretBuffer, std::errc>
{
  if (!is_valid(cost))
  {
    return std::unexpected(std::errc::invalid_argument);
  }
  const std::size_t memory_bytes = std::size_t{cost.memory_kib} * 1024;

  auto key = SecretBuffer::allocate(key_size);
  if (!key)
  {
    return std::unexpected(key.error());
  }

  const int result = crypto_pwhash(reinterpret_cast<unsigned char*>(key->bytes().data()), key->size(),
                                   reinterpret_cast<const char*>(password.data()), password.size(),
                                   reinterpret_cast<const unsigned char*>(salt.data()), cost.passes, memory_bytes,
                                   crypto_pwhash_ALG_ARGON2ID13);
  if (result != 0)
  {
    return std::unexpected(std::errc::not_enough_memory);
  }

  return key;
}

// ---------------------------------------------------------------------------------------------------------------------
