module;

#include <sodium.h>

#include <cstddef>
#include <expected>
#include <span>
#include <system_error>

module epm.crypto;

using epm::crypto::SecretBuffer;
using epm::crypto::SodiumFree;

// ---------------------------------------------------------------------------------------------------------------------

auto SodiumFree::operator()(std::byte* data) const noexcept -> void
{
  sodium_free(data);
}

// ---------------------------------------------------------------------------------------------------------------------

auto SecretBuffer::allocate(std::size_t size) noexcept -> std::expected<SecretBuffer, std::errc>
{
  if (sodium_init() < 0)
  {
    return std::unexpected(std::errc::state_not_recoverable);
  }

  SecretBuffer buffer;
  if (size == 0)
  {
    return buffer;
  }

  buffer.data_.reset(static_cast<std::byte*>(sodium_malloc(size)));

  if (!buffer.data_)
  {
    return std::unexpected(std::errc::not_enough_memory);
  }

  sodium_memzero(buffer.data_.get(), size);
  buffer.size_ = size;
  return buffer;
}

// ---------------------------------------------------------------------------------------------------------------------
