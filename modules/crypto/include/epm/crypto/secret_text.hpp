#pragma once

#include <cstddef>
#include <memory>
#include <vector>

namespace epm::crypto
{
  void wipe(void* data, std::size_t size) noexcept;

  template <typename T>
  struct WipingAllocator : std::allocator<T>
  {
    using value_type = T;
    using std::allocator<T>::allocator;

    void deallocate(T* data, std::size_t count) noexcept;
  };

  using SecretText = std::vector<char, WipingAllocator<char>>;
}

#include <epm/crypto/secret_text.i.hpp>
