#pragma once

#include <cstdint>

namespace epm::crypto
{
  enum class Error : std::uint8_t
  {
    initialization_failed,
    out_of_memory,
  };
}
