module;

#include <cstddef>
#include <memory>
#include <ranges>
#include <vector>

export module epm.crypto:secret_text;

import :concepts;

// ---------------------------------------------------------------------------------------------------------------------

export namespace epm::crypto
{
  inline namespace v0
  {
    auto wipe(void* data, std::size_t size) noexcept -> void;

    template <WipeableRange R>
    auto wipe(R& range) noexcept -> void;

    template <Wipeable T>
    struct WipingAllocator : std::allocator<T>
    {
      using value_type = T;
      using std::allocator<T>::allocator;

      auto deallocate(T* data, std::size_t count) noexcept -> void;
    };

    using SecretText = std::vector<char, WipingAllocator<char>>;
    using SecretBytes = std::vector<std::byte, WipingAllocator<std::byte>>;
  }
}

// ---------------------------------------------------------------------------------------------------------------------

template <epm::crypto::WipeableRange R>
auto epm::crypto::wipe(R& range) noexcept -> void
{
  wipe(std::ranges::data(range), std::ranges::size(range) * sizeof(std::ranges::range_value_t<R>));
}

// ---------------------------------------------------------------------------------------------------------------------

template <epm::crypto::Wipeable T>
auto epm::crypto::WipingAllocator<T>::deallocate(T* data, std::size_t count) noexcept -> void
{
  wipe(data, count * sizeof(T));
  std::allocator<T>::deallocate(data, count);
}

// ---------------------------------------------------------------------------------------------------------------------
