#include <epm/crypto/random.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <print>
#include <span>

using epm::crypto::fill_random;

// ---------------------------------------------------------------------------------------------------------------------

namespace
{
  auto check(bool condition, const char* name) -> bool
  {
    if (!condition)
    {
      std::println("FAIL: {}", name);
    }
    return condition;
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto fills_with_different_values() -> bool
  {
    std::array<std::byte, 32> first{};
    std::array<std::byte, 32> second{};
    const bool filled = fill_random(first).has_value() && fill_random(second).has_value();
    const bool not_zero = std::ranges::any_of(first, [](std::byte b) -> bool { return b != std::byte{0}; });
    return check(filled, "fill succeeds") && check(not_zero, "output is not all zero") &&
           check(first != second, "two fills differ");
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto accepts_empty_output() -> bool
  {
    return check(fill_random(std::span<std::byte>{}).has_value(), "empty output succeeds");
  }
}

// ---------------------------------------------------------------------------------------------------------------------

auto main() -> int
{
  const bool ok = fills_with_different_values() && accepts_empty_output();
  return ok ? 0 : 1;
}

// ---------------------------------------------------------------------------------------------------------------------
