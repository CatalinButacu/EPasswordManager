#include <array>
#include <contracts>
#include <cstddef>
#include <cstdio>
#include <cstdlib>

import epm.crypto;

using epm::crypto::KdfCost;
using epm::crypto::salt_size;

// ---------------------------------------------------------------------------------------------------------------------

auto handle_contract_violation(const std::contracts::contract_violation& violation) -> void
{
  std::fprintf(stderr, "contract violation: %s\n", violation.comment());
  std::_Exit(3);
}

// ---------------------------------------------------------------------------------------------------------------------

auto main() -> int
{
  const std::array<std::byte, 1> password{};
  const std::array<std::byte, salt_size> salt{};
  [[maybe_unused]] const auto result = epm::crypto::derive_key(password, salt, KdfCost{0, 8});
  return 0;
}

// ---------------------------------------------------------------------------------------------------------------------
