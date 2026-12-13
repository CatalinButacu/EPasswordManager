#pragma once

// ---------------------------------------------------------------------------------------------------------------------

template <typename T>
void epm::crypto::WipingAllocator<T>::deallocate(T* data, std::size_t count) noexcept
{
  wipe(data, count * sizeof(T));
  std::allocator<T>::deallocate(data, count);
}

// ---------------------------------------------------------------------------------------------------------------------
