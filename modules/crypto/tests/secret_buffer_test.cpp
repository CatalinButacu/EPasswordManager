#include <epm/crypto/secret_buffer.hpp>

#include <algorithm>
#include <cstddef>
#include <print>
#include <type_traits>
#include <utility>

using epm::crypto::SecretBuffer;

// ---------------------------------------------------------------------------------------------------------------------

static_assert(!std::is_copy_constructible_v<SecretBuffer>);
static_assert(!std::is_copy_assignable_v<SecretBuffer>);
static_assert(std::is_nothrow_move_constructible_v<SecretBuffer>);
static_assert(std::is_nothrow_move_assignable_v<SecretBuffer>);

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

  auto allocates_zeroed_memory() -> bool
  {
    auto buffer = SecretBuffer::allocate(32);
    return check(buffer.has_value(), "allocate 32") && check(buffer->size() == 32, "size is 32") &&
           check(std::ranges::all_of(buffer->bytes(), [](std::byte b) -> bool { return b == std::byte{0}; }),
                 "memory is zeroed");
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto zero_size_is_empty() -> bool
  {
    auto buffer = SecretBuffer::allocate(0);
    return check(buffer.has_value(), "allocate 0") && check(buffer->empty(), "size 0 is empty");
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto move_transfers_ownership() -> bool
  {
    auto source = SecretBuffer::allocate(16);
    if (!check(source.has_value(), "allocate 16"))
    {
      return false;
    }
    source->bytes()[0] = std::byte{0x5a};

    SecretBuffer moved = std::move(*source);
    bool ok = check(source->empty(), "source empty after move") && check(moved.size() == 16, "target has size") &&
              check(moved.bytes()[0] == std::byte{0x5a}, "target has data");

    auto other = SecretBuffer::allocate(8);
    if (!check(other.has_value(), "allocate 8"))
    {
      return false;
    }
    *other = std::move(moved);
    return ok && check(moved.empty(), "source empty after move assign") &&
           check(other->size() == 16, "assigned target has size");
  }
}

// ---------------------------------------------------------------------------------------------------------------------

auto main() -> int
{
  const bool ok = allocates_zeroed_memory() && zero_size_is_empty() && move_transfers_ownership();
  return ok ? 0 : 1;
}

// ---------------------------------------------------------------------------------------------------------------------
