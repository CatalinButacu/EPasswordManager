#pragma once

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
