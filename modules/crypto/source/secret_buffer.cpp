#include <epm/crypto/secret_buffer.hpp>

#include <sodium.h>

#include <utility>

using epm::crypto::Error;
using epm::crypto::SecretBuffer;

std::expected<SecretBuffer, Error> SecretBuffer::allocate(std::size_t size) noexcept
{
  if (sodium_init() < 0)
  {
    return std::unexpected(Error::initialization_failed);
  }
  if (size == 0)
  {
    return SecretBuffer{};
  }
  void* memory = sodium_malloc(size);
  if (memory == nullptr)
  {
    return std::unexpected(Error::out_of_memory);
  }
  sodium_memzero(memory, size);
  return SecretBuffer{static_cast<std::byte*>(memory), size};
}

// ---------------------------------------------------------------------------------------------------------------------

SecretBuffer::SecretBuffer(std::byte* data, std::size_t size) noexcept : data_{data}, size_{size}
{
}

// ---------------------------------------------------------------------------------------------------------------------

SecretBuffer::SecretBuffer(SecretBuffer&& other) noexcept
    : data_{std::exchange(other.data_, nullptr)}, size_{std::exchange(other.size_, 0)}
{
}

// ---------------------------------------------------------------------------------------------------------------------

SecretBuffer& SecretBuffer::operator=(SecretBuffer&& other) noexcept
{
  if (this != &other)
  {
    release();
    data_ = std::exchange(other.data_, nullptr);
    size_ = std::exchange(other.size_, 0);
  }
  return *this;
}

// ---------------------------------------------------------------------------------------------------------------------

SecretBuffer::~SecretBuffer()
{
  release();
}

// ---------------------------------------------------------------------------------------------------------------------

void SecretBuffer::release() noexcept
{
  if (data_ != nullptr)
  {
    sodium_free(data_);
    data_ = nullptr;
    size_ = 0;
  }
}

// ---------------------------------------------------------------------------------------------------------------------

std::span<std::byte> SecretBuffer::bytes() noexcept
{
  return {data_, size_};
}

// ---------------------------------------------------------------------------------------------------------------------

std::span<const std::byte> SecretBuffer::bytes() const noexcept
{
  return {data_, size_};
}

// ---------------------------------------------------------------------------------------------------------------------

std::size_t SecretBuffer::size() const noexcept
{
  return size_;
}

// ---------------------------------------------------------------------------------------------------------------------

bool SecretBuffer::empty() const noexcept
{
  return size_ == 0;
}
