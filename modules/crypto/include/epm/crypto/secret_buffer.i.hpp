#pragma once

// ---------------------------------------------------------------------------------------------------------------------

inline std::span<std::byte> epm::crypto::SecretBuffer::bytes() noexcept
{
  return {data_.get(), size()};
}

// ---------------------------------------------------------------------------------------------------------------------

inline std::span<const std::byte> epm::crypto::SecretBuffer::bytes() const noexcept
{
  return {data_.get(), size()};
}

// ---------------------------------------------------------------------------------------------------------------------

inline std::size_t epm::crypto::SecretBuffer::size() const noexcept
{
  return data_ ? size_ : 0;
}

// ---------------------------------------------------------------------------------------------------------------------

inline bool epm::crypto::SecretBuffer::empty() const noexcept
{
  return data_ == nullptr;
}

// ---------------------------------------------------------------------------------------------------------------------
