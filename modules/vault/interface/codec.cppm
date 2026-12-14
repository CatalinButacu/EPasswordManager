module;

#include <cstddef>
#include <expected>
#include <span>
#include <system_error>
#include <vector>

export module epm.vault:codec;

import epm.crypto;
import :entry;

// ---------------------------------------------------------------------------------------------------------------------

export namespace epm::vault
{
  inline namespace v0
  {
    [[nodiscard]] auto encode(std::span<const Entry> entries) -> epm::crypto::SecretBytes;
    [[nodiscard]] auto decode(std::span<const std::byte> data) -> std::expected<std::vector<Entry>, std::errc>;
  }
}

// ---------------------------------------------------------------------------------------------------------------------
