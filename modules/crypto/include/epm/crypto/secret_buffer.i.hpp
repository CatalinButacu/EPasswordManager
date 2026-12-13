#pragma once

// ---------------------------------------------------------------------------------------------------------------------

inline auto epm::crypto::SecretBuffer::bytes() noexcept -> std::span<std::byte>
{
  return {data_.get(), size()};
}

// ---------------------------------------------------------------------------------------------------------------------

inline auto epm::crypto::SecretBuffer::bytes() const noexcept -> std::span<const std::byte>
{
  return {data_.get(), size()};
}

// ---------------------------------------------------------------------------------------------------------------------

inline auto epm::crypto::SecretBuffer::size() const noexcept -> std::size_t
{
  return data_ ? size_ : 0;
}

// ---------------------------------------------------------------------------------------------------------------------

inline auto epm::crypto::SecretBuffer::empty() const noexcept -> bool
{
  return data_ == nullptr;
}

// ---------------------------------------------------------------------------------------------------------------------
