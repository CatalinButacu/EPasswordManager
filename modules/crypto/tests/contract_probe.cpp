#include <array>
#include <contracts>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <string_view>

import epm.crypto;

using epm::crypto::KdfCost;
using epm::crypto::salt_size;
using epm::crypto::seal_overhead;

// -------------------------------------------------------------------------------------------------

auto handle_contract_violation(const std::contracts::contract_violation& violation) -> void
{
  const auto comment = violation.comment();
  std::fprintf(stderr, "contract violation: %s\n", comment);
  std::_Exit(3);
}

// -------------------------------------------------------------------------------------------------

namespace
{
  auto probe_key_contract(std::string_view name) -> bool
  {
    if (name == "derive_key")
    {
      const std::array<std::byte, 1> password{};
      const std::array<std::byte, salt_size> salt{};
      [[maybe_unused]] const auto result = epm::crypto::derive_key(password, salt, KdfCost{0, 8});
      return true;
    }

    if (name == "seal")
    {
      const std::array<std::byte, 16> key{};
      [[maybe_unused]] const auto result = epm::crypto::seal(key, {}, {});
      return true;
    }

    if (name == "open")
    {
      const std::array<std::byte, 16> key{};
      const std::array<std::byte, seal_overhead> sealed{};
      [[maybe_unused]] const auto result = epm::crypto::open(key, sealed, {});
      return true;
    }

    return false;
  }
}

// -------------------------------------------------------------------------------------------------

auto main(int argc, char** argv) -> int
{
  if (argc < 2)
  {
    return 2;
  }

  const std::string_view name{argv[1]};
  if (probe_key_contract(name))
  {
    return 0;
  }

  if (name == "random_index")
  {
    [[maybe_unused]] const auto result = epm::crypto::random_index(0);
    return 0;
  }

  if (name == "sign")
  {
    const std::array<std::byte, 16> secret{};
    [[maybe_unused]] const auto result = epm::crypto::sign(secret, {});
    return 0;
  }

  if (name == "wipe")
  {
    epm::crypto::wipe(nullptr, 1);
    return 0;
  }

  return 2;
}

// -------------------------------------------------------------------------------------------------
