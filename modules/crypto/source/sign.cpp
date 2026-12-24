// Ed25519 signatures
module;

#include <epm/contracts.hpp>

#include <sodium.h>

#include <array>
#include <cstddef>
#include <expected>
#include <span>
#include <system_error>
#include <utility>

module epm.crypto;

static_assert(epm::crypto::sign_public_size == crypto_sign_PUBLICKEYBYTES);
static_assert(epm::crypto::sign_secret_size == crypto_sign_SECRETKEYBYTES);
static_assert(epm::crypto::signature_size == crypto_sign_BYTES);

// -------------------------------------------------------------------------------------------------

namespace
{
  auto message_data(std::span<const std::byte> message) noexcept -> const unsigned char*
  {
    static constexpr unsigned char empty = 0;
    if (message.empty())
    {
      return &empty;
    }

    return reinterpret_cast<const unsigned char*>(message.data());
  }
}

// -------------------------------------------------------------------------------------------------

auto epm::crypto::make_sign_keys() noexcept -> std::expected<SignKeys, std::errc>
{
  if (sodium_init() < 0)
  {
    return std::unexpected(std::errc::state_not_recoverable);
  }

  auto secret = SecretBuffer::allocate(sign_secret_size);
  if (!secret)
  {
    return std::unexpected(secret.error());
  }

  SignKeys keys{std::move(*secret), {}};
  const auto secret_bytes = keys.secret.bytes();
  const int result = crypto_sign_keypair(reinterpret_cast<unsigned char*>(keys.public_key.data()),
                                         reinterpret_cast<unsigned char*>(secret_bytes.data()));
  if (result != 0)
  {
    return std::unexpected(std::errc::state_not_recoverable);
  }

  return keys;
}

// -------------------------------------------------------------------------------------------------

auto epm::crypto::sign(std::span<const std::byte> secret,
                       std::span<const std::byte> message) noexcept
    -> std::expected<std::array<std::byte, signature_size>, std::errc>
{
  EPM_ASSERT(secret.size() == sign_secret_size);

  if (sodium_init() < 0)
  {
    return std::unexpected(std::errc::state_not_recoverable);
  }

  std::array<std::byte, signature_size> signature;
  const int result = crypto_sign_detached(reinterpret_cast<unsigned char*>(signature.data()),
                                          nullptr, message_data(message), message.size(),
                                          reinterpret_cast<const unsigned char*>(secret.data()));
  if (result != 0)
  {
    return std::unexpected(std::errc::state_not_recoverable);
  }

  return signature;
}

// -------------------------------------------------------------------------------------------------

auto epm::crypto::verify(std::span<const std::byte, sign_public_size> public_key,
                         std::span<const std::byte> message,
                         std::span<const std::byte, signature_size> signature) noexcept -> bool
{
  if (sodium_init() < 0)
  {
    return false;
  }

  const int result = crypto_sign_verify_detached(
      reinterpret_cast<const unsigned char*>(signature.data()), message_data(message),
      message.size(), reinterpret_cast<const unsigned char*>(public_key.data()));
  return result == 0;
}

// -------------------------------------------------------------------------------------------------
