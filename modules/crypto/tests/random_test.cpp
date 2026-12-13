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
bool check(bool condition, const char* name)
{
  if (!condition)
  {
    std::println("FAIL: {}", name);
  }
  return condition;
}

// ---------------------------------------------------------------------------------------------------------------------

bool fills_with_different_values()
{
  std::array<std::byte, 32> first{};
  std::array<std::byte, 32> second{};
  const bool filled = fill_random(first).has_value() && fill_random(second).has_value();
  const bool not_zero = std::ranges::any_of(first, [](std::byte b) { return b != std::byte{0}; });
  return check(filled, "fill succeeds") && check(not_zero, "output is not all zero") &&
         check(first != second, "two fills differ");
}

// ---------------------------------------------------------------------------------------------------------------------

bool accepts_empty_output()
{
  return check(fill_random(std::span<std::byte>{}).has_value(), "empty output succeeds");
}
}

// ---------------------------------------------------------------------------------------------------------------------

int main()
{
  const bool ok = fills_with_different_values() && accepts_empty_output();
  return ok ? 0 : 1;
}

// ---------------------------------------------------------------------------------------------------------------------
