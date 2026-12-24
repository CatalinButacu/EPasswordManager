module;

#include <cstddef>

export module epm.vault:merge;

import :store;

// -------------------------------------------------------------------------------------------------

export namespace epm::vault
{
  inline namespace v0
  {
    struct MergeResult
    {
      Vault vault;
      std::size_t from_remote = 0;
    };

    [[nodiscard]] auto merge(const Vault& local, const Vault& remote) -> MergeResult;
  }
}

// -------------------------------------------------------------------------------------------------
