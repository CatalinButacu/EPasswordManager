#pragma once

#include <epm/vault/entry.hpp>

#include <expected>
#include <span>
#include <string_view>
#include <system_error>
#include <vector>

namespace epm::vault
{
class Vault
{
public:
  [[nodiscard]] std::expected<EntryId, std::errc> add(Entry entry);
  [[nodiscard]] std::expected<void, std::errc> update(Entry entry);
  [[nodiscard]] std::expected<void, std::errc> remove(const EntryId& id);

  [[nodiscard]] const Entry* find(const EntryId& id) const noexcept;
  [[nodiscard]] std::vector<const Entry*> search(std::string_view text) const;
  [[nodiscard]] std::span<const Entry> entries() const noexcept;

private:
  Entry* find_live(const EntryId& id) noexcept;

  std::vector<Entry> entries_;
};
}
