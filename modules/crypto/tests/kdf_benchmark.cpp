// KDF: Key Derivation Function
#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <print>
#include <span>
#include <string_view>

import epm.crypto;

using epm::crypto::KdfCost;

// ---------------------------------------------------------------------------------------------------------------------

namespace
{
  void measure(std::string_view name, KdfCost cost)
  {
    constexpr std::string_view password = "correct horse battery staple";
    const std::array<std::byte, epm::crypto::salt_size> salt{};
    constexpr int runs = 5;

    auto best = std::chrono::milliseconds::max();
    for (int run = 0; run < runs; ++run)
    {
      const auto start = std::chrono::steady_clock::now();
      auto key = epm::crypto::derive_key(std::as_bytes(std::span{password.data(), password.size()}), salt, cost);
      const auto elapsed =
          std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start);
      if (!key)
      {
        std::println("{}: failed", name);
        return;
      }
      best = std::min(best, elapsed);
    }
    std::println("{:12} passes={} memory={} MiB  best of {}: {} ms", name, cost.passes, cost.memory_kib / 1024, runs,
                 best.count());
  }
}

// ---------------------------------------------------------------------------------------------------------------------

auto main() -> int
{
  measure("interactive", epm::crypto::kdf_interactive);
  measure("64MiB x4", KdfCost{4, 64 * 1024});
  measure("64MiB x6", KdfCost{6, 64 * 1024});
  measure("64MiB x8", KdfCost{8, 64 * 1024});
  measure("moderate", epm::crypto::kdf_moderate);
}

// ---------------------------------------------------------------------------------------------------------------------
