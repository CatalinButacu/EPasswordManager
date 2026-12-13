#include <epm/crypto/secret_buffer.hpp>

#include <sodium.h>

using epm::crypto::Error;
using epm::crypto::SecretBuffer;
using epm::crypto::SodiumFree;

void SodiumFree::operator()(std::byte* data) const noexcept
{
  sodium_free(data);
}

// ---------------------------------------------------------------------------------------------------------------------

std::expected<SecretBuffer, Error> SecretBuffer::allocate(std::size_t size) noexcept
{
  if (sodium_init() < 0)
  {
    return std::unexpected(Error::initialization_failed);
  }
  SecretBuffer buffer;
  if (size == 0)
  {
    return buffer;
  }
  buffer.data_.reset(static_cast<std::byte*>(sodium_malloc(size)));
  if (!buffer.data_)
  {
    return std::unexpected(Error::out_of_memory);
  }
  sodium_memzero(buffer.data_.get(), size);
  buffer.size_ = size;
  return buffer;
}
