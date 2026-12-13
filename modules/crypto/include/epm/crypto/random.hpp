#pragma once

#include <cstddef>
#include <expected>
#include <span>
#include <system_error>

namespace epm::crypto
{
  [[nodiscard]] auto fill_random(std::span<std::byte> output) noexcept -> std::expected<void, std::errc>;
}
