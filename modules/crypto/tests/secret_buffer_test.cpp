#include <epm/crypto/secret_buffer.hpp>

#include <algorithm>
#include <cstddef>
#include <type_traits>
#include <utility>

#include <catch2/catch_test_macros.hpp>

using epm::crypto::SecretBuffer;

// ---------------------------------------------------------------------------------------------------------------------

static_assert(!std::is_copy_constructible_v<SecretBuffer>);
static_assert(!std::is_copy_assignable_v<SecretBuffer>);
static_assert(std::is_nothrow_move_constructible_v<SecretBuffer>);
static_assert(std::is_nothrow_move_assignable_v<SecretBuffer>);

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("allocate gives zeroed memory")
{
  const auto buffer = SecretBuffer::allocate(32);
  REQUIRE(buffer.has_value());
  CHECK(buffer->size() == 32);

  const auto is_zero = [](std::byte b) -> bool
  {
    return b == std::byte{0};
  };
  CHECK(std::ranges::all_of(buffer->bytes(), is_zero));
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("allocate zero gives empty buffer")
{
  const auto buffer = SecretBuffer::allocate(0);
  REQUIRE(buffer.has_value());
  CHECK(buffer->empty());
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("move transfers ownership")
{
  auto source = SecretBuffer::allocate(16);
  REQUIRE(source.has_value());
  source->bytes()[0] = std::byte{0x5a};

  SecretBuffer moved = std::move(*source);
  CHECK(source->empty());
  CHECK(moved.size() == 16);
  CHECK(moved.bytes()[0] == std::byte{0x5a});

  auto other = SecretBuffer::allocate(8);
  REQUIRE(other.has_value());
  *other = std::move(moved);
  CHECK(moved.empty());
  CHECK(other->size() == 16);
}

// ---------------------------------------------------------------------------------------------------------------------
