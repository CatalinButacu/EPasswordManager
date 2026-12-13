#pragma once

#include <epm/crypto/error.hpp>

#include <cstddef>
#include <expected>
#include <span>

namespace epm::crypto
{
  class SecretBuffer
  {
  public:
    [[nodiscard]] static std::expected<SecretBuffer, Error> allocate(std::size_t size) noexcept;

    SecretBuffer() noexcept = default;
    SecretBuffer(const SecretBuffer&) = delete;
    SecretBuffer& operator=(const SecretBuffer&) = delete;
    SecretBuffer(SecretBuffer&& other) noexcept;
    SecretBuffer& operator=(SecretBuffer&& other) noexcept;
    ~SecretBuffer();

    [[nodiscard]] std::span<std::byte> bytes() noexcept;
    [[nodiscard]] std::span<const std::byte> bytes() const noexcept;
    [[nodiscard]] std::size_t size() const noexcept;
    [[nodiscard]] bool empty() const noexcept;

  private:
    SecretBuffer(std::byte* data, std::size_t size) noexcept;
    void release() noexcept;

    std::byte* data_ = nullptr;
    std::size_t size_ = 0;
  };
}
