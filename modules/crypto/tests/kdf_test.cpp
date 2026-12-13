#include <epm/crypto/kdf.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <print>
#include <span>
#include <string_view>
#include <system_error>

using epm::crypto::derive_key;
using epm::crypto::KdfCost;
using epm::crypto::salt_size;

// ---------------------------------------------------------------------------------------------------------------------

namespace
{
constexpr KdfCost fast_cost{1, 8};

bool check(bool condition, const char* name)
{
  if (!condition)
  {
    std::println("FAIL: {}", name);
  }
  return condition;
}

// ---------------------------------------------------------------------------------------------------------------------

std::span<const std::byte> as_bytes(std::string_view text)
{
  return std::as_bytes(std::span{text.data(), text.size()});
}

// ---------------------------------------------------------------------------------------------------------------------

bool same_input_gives_same_key()
{
  const std::array<std::byte, salt_size> salt{std::byte{1}};
  auto first = derive_key(as_bytes("correct horse"), salt, fast_cost);
  auto second = derive_key(as_bytes("correct horse"), salt, fast_cost);
  return check(first && second, "derive succeeds") && check(first->size() == epm::crypto::key_size, "key size") &&
         check(std::ranges::equal(first->bytes(), second->bytes()), "same input, same key");
}

// ---------------------------------------------------------------------------------------------------------------------

bool different_input_gives_different_key()
{
  const std::array<std::byte, salt_size> salt_a{std::byte{1}};
  const std::array<std::byte, salt_size> salt_b{std::byte{2}};
  auto base = derive_key(as_bytes("correct horse"), salt_a, fast_cost);
  auto other_salt = derive_key(as_bytes("correct horse"), salt_b, fast_cost);
  auto other_password = derive_key(as_bytes("correct horsf"), salt_a, fast_cost);
  return check(base && other_salt && other_password, "derive succeeds") &&
         check(!std::ranges::equal(base->bytes(), other_salt->bytes()), "other salt, other key") &&
         check(!std::ranges::equal(base->bytes(), other_password->bytes()), "other password, other key");
}

// ---------------------------------------------------------------------------------------------------------------------

bool rejects_too_low_cost()
{
  const std::array<std::byte, salt_size> salt{};
  auto key = derive_key(as_bytes("x"), salt, KdfCost{0, 8});
  return check(!key && key.error() == std::errc::invalid_argument, "zero passes rejected");
}
}

// ---------------------------------------------------------------------------------------------------------------------

int main()
{
  const bool ok = same_input_gives_same_key() && different_input_gives_different_key() && rejects_too_low_cost();
  return ok ? 0 : 1;
}

// ---------------------------------------------------------------------------------------------------------------------
