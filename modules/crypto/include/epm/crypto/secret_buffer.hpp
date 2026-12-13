#pragma once

#include <epm/crypto/error.hpp>

#include <cstddef>
#include <expected>
#include <memory>
#include <span>

namespace epm::crypto
{
struct SodiumFree
{
  void operator()(std::byte* data) const noexcept;
};

class SecretBuffer
{
public:
  [[nodiscard]] static std::expected<SecretBuffer, Error> allocate(std::size_t size) noexcept;

  [[nodiscard]] std::span<std::byte> bytes() noexcept;
  [[nodiscard]] std::span<const std::byte> bytes() const noexcept;
  [[nodiscard]] std::size_t size() const noexcept;
  [[nodiscard]] bool empty() const noexcept;

private:
  std::unique_ptr<std::byte[], SodiumFree> data_;
  std::size_t size_ = 0;
};
}

#include <epm/crypto/secret_buffer.i.hpp>
