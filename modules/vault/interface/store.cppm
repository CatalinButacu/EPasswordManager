module;

#include <expected>
#include <span>
#include <string_view>
#include <system_error>
#include <vector>

export module epm.vault:store;

import :entry;

// ---------------------------------------------------------------------------------------------------------------------

export namespace epm::vault
{
  inline namespace v0
  {
    class Vault
    {
    public:
      Vault() = default;
      explicit Vault(std::vector<Entry> entries) noexcept;

      [[nodiscard]] auto add(Entry entry) -> std::expected<EntryId, std::errc>;
      [[nodiscard]] auto update(Entry entry) -> std::expected<void, std::errc>;
      [[nodiscard]] auto remove(const EntryId& id) -> std::expected<void, std::errc>;

      [[nodiscard]] auto find(const EntryId& id) const noexcept -> const Entry*;
      [[nodiscard]] auto search(std::string_view text) const -> std::vector<const Entry*>;
      [[nodiscard]] auto entries() const noexcept -> std::span<const Entry>;

    private:
      auto find_live(const EntryId& id) noexcept -> Entry*;

      std::vector<Entry> entries_;
    };
  }
}

// ---------------------------------------------------------------------------------------------------------------------
