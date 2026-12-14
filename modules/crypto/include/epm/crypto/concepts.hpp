#pragma once

#include <ranges>
#include <type_traits>

namespace epm::crypto
{
  template <typename T>
  concept Wipeable = std::is_trivially_copyable_v<T>;

  template <typename R>
  concept WipeableRange =
      std::ranges::contiguous_range<R> && std::ranges::sized_range<R> && Wipeable<std::ranges::range_value_t<R>>;
}
