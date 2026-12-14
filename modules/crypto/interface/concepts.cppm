module;

#include <ranges>
#include <type_traits>

export module epm.crypto:concepts;

// ---------------------------------------------------------------------------------------------------------------------

export namespace epm::crypto
{
  inline namespace v0
  {
    template <typename T>
    concept Wipeable = std::is_trivially_copyable_v<T>;

    template <typename R>
    concept WipeableRange =
        std::ranges::contiguous_range<R> && std::ranges::sized_range<R> && Wipeable<std::ranges::range_value_t<R>>;
  }
}

// ---------------------------------------------------------------------------------------------------------------------
