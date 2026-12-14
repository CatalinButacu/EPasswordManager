#pragma once

// ---------------------------------------------------------------------------------------------------------------------

constexpr auto epm::crypto::is_valid(KdfCost cost) noexcept -> bool
{
  return cost.passes >= kdf_min_passes && cost.memory_kib >= kdf_min_memory_kib;
}

// ---------------------------------------------------------------------------------------------------------------------

consteval auto epm::crypto::make_kdf_cost(std::uint32_t passes, std::uint32_t memory_kib) -> KdfCost
{
  const KdfCost cost{passes, memory_kib};
  if (!is_valid(cost))
  {
    throw std::invalid_argument("KdfCost below the libsodium minimum");
  }
  return cost;
}

// ---------------------------------------------------------------------------------------------------------------------
