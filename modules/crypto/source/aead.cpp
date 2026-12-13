#include <epm/crypto/aead.hpp>

#include <sodium.h>

#include <new>

using epm::crypto::SecretBuffer;

static_assert(epm::crypto::key_size == crypto_aead_xchacha20poly1305_ietf_KEYBYTES);
static_assert(epm::crypto::nonce_size == crypto_aead_xchacha20poly1305_ietf_NPUBBYTES);
static_assert(epm::crypto::tag_size == crypto_aead_xchacha20poly1305_ietf_ABYTES);

// ---------------------------------------------------------------------------------------------------------------------

namespace
{
unsigned char* as_uchar(std::byte* data) noexcept
{
  return reinterpret_cast<unsigned char*>(data);
}

// ---------------------------------------------------------------------------------------------------------------------

const unsigned char* as_uchar(const std::byte* data) noexcept
{
  return reinterpret_cast<const unsigned char*>(data);
}
}

// ---------------------------------------------------------------------------------------------------------------------

std::expected<std::vector<std::byte>, std::errc> epm::crypto::seal(std::span<const std::byte> key,
                                                                   std::span<const std::byte> plain,
                                                                   std::span<const std::byte> associated) noexcept
{
  if (key.size() != key_size)
  {
    return std::unexpected(std::errc::invalid_argument);
  }
  if (sodium_init() < 0)
  {
    return std::unexpected(std::errc::state_not_recoverable);
  }

  std::vector<std::byte> sealed;
  try
  {
    sealed.resize(seal_overhead + plain.size());
  }
  catch (const std::bad_alloc&)
  {
    return std::unexpected(std::errc::not_enough_memory);
  }

  randombytes_buf(sealed.data(), nonce_size);
  crypto_aead_xchacha20poly1305_ietf_encrypt(as_uchar(sealed.data() + nonce_size), nullptr, as_uchar(plain.data()),
                                             plain.size(), as_uchar(associated.data()), associated.size(), nullptr,
                                             as_uchar(sealed.data()), as_uchar(key.data()));
  return sealed;
}

// ---------------------------------------------------------------------------------------------------------------------

std::expected<SecretBuffer, std::errc> epm::crypto::open(std::span<const std::byte> key,
                                                         std::span<const std::byte> sealed,
                                                         std::span<const std::byte> associated) noexcept
{
  if (key.size() != key_size || sealed.size() < seal_overhead)
  {
    return std::unexpected(std::errc::invalid_argument);
  }

  auto plain = SecretBuffer::allocate(sealed.size() - seal_overhead);
  if (!plain)
  {
    return std::unexpected(plain.error());
  }

  const int result = crypto_aead_xchacha20poly1305_ietf_decrypt(
      as_uchar(plain->bytes().data()), nullptr, nullptr, as_uchar(sealed.data() + nonce_size),
      sealed.size() - nonce_size, as_uchar(associated.data()), associated.size(), as_uchar(sealed.data()),
      as_uchar(key.data()));
  if (result != 0)
  {
    return std::unexpected(std::errc::bad_message);
  }

  return plain;
}

// ---------------------------------------------------------------------------------------------------------------------
