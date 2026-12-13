#pragma once

#include <cstddef>
#include <expected>
#include <memory>
#include <span>
#include <system_error>

namespace epm::crypto
{
  struct SodiumFree
  {
    void operator()(std::byte* data) const noexcept;
  };

  class SecretBuffer
  {
  public:
    [[nodiscard]] static auto allocate(std::size_t size) noexcept -> std::expected<SecretBuffer, std::errc>;

    [[nodiscard]] auto bytes() noexcept -> std::span<std::byte>;
    [[nodiscard]] auto bytes() const noexcept -> std::span<const std::byte>;
    [[nodiscard]] auto size() const noexcept -> std::size_t;
    [[nodiscard]] auto empty() const noexcept -> bool;

  private:
    std::unique_ptr<std::byte[], SodiumFree> data_;
    std::size_t size_ = 0;
  };
}

#include <epm/crypto/secret_buffer.i.hpp>
