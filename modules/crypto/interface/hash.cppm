module;

#include <array>
#include <cstddef>
#include <span>

export module epm.crypto:hash;

export namespace epm::crypto
{
  inline namespace v0
  {
    inline constexpr std::size_t sha256_size = 32;

    [[nodiscard]] auto sha256(std::span<const std::byte> data) noexcept
        -> std::array<std::byte, sha256_size>;
  }
}
