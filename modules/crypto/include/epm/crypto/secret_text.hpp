#pragma once

#include <epm/crypto/concepts.hpp>

#include <cstddef>
#include <memory>
#include <vector>

namespace epm::crypto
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
}

#include <epm/crypto/secret_text.i.hpp>
