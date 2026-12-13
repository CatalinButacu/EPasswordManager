#include <epm/vault/vault.hpp>

#include <print>
#include <string_view>
#include <system_error>

using epm::vault::Entry;
using epm::vault::Vault;

// ---------------------------------------------------------------------------------------------------------------------

namespace
{
  auto check(bool condition, const char* name) -> bool
  {
    if (!condition)
    {
      std::println("FAIL: {}", name);
    }
    return condition;
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto secret(std::string_view text) -> epm::crypto::SecretText
  {
    return {text.begin(), text.end()};
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto add_and_find() -> bool
  {
    Vault vault;
    auto id = vault.add(Entry{.title = "Bank", .username = "me", .password = secret("pw")});
    const Entry* entry = id ? vault.find(*id) : nullptr;
    return check(entry != nullptr, "added entry found") && check(entry->title == "Bank", "title kept") &&
           check(entry->created.time_since_epoch().count() > 0, "created set") &&
           check(entry->changed == entry->created, "changed equals created");
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto update_keeps_created() -> bool
  {
    Vault vault;
    auto id = vault.add(Entry{.title = "Bank"});
    Entry changed = Entry{.id = *id, .title = "My Bank"};
    const bool updated = vault.update(std::move(changed)).has_value();
    const Entry* entry = vault.find(*id);
    auto unknown = vault.update(Entry{.title = "nobody"});
    return check(updated, "update succeeds") && check(entry->title == "My Bank", "title changed") &&
           check(entry->created.time_since_epoch().count() > 0, "created kept") &&
           check(!unknown && unknown.error() == std::errc::invalid_argument, "unknown id rejected");
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto remove_leaves_tombstone() -> bool
  {
    Vault vault;
    auto id = vault.add(Entry{.title = "Bank", .password = secret("pw")});
    const bool removed = vault.remove(*id).has_value();
    const Entry* entry = vault.find(*id);
    return check(removed, "remove succeeds") && check(entry->deleted, "marked deleted") &&
           check(entry->title.empty() && entry->password.empty(), "content cleared") &&
           check(vault.search("").empty(), "deleted not in search") &&
           check(!vault.remove(*id), "second remove rejected") &&
           check(!vault.update(Entry{.id = *id}), "update of deleted rejected");
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto search_ignores_case() -> bool
  {
    Vault vault;
    (void)vault.add(Entry{.title = "Bank", .url = "https://bank.example"});
    (void)vault.add(Entry{.title = "Mail", .username = "Me@Mail.example"});
    return check(vault.search("BANK").size() == 1, "title match") &&
           check(vault.search("me@mail").size() == 1, "username match") &&
           check(vault.search("example").size() == 2, "url and username match") &&
           check(vault.search("").size() == 2, "empty query lists all") &&
           check(vault.search("zzz").empty(), "no match");
  }
}

// ---------------------------------------------------------------------------------------------------------------------

auto main() -> int
{
  const bool ok = add_and_find() && update_keeps_created() && remove_leaves_tombstone() && search_ignores_case();
  return ok ? 0 : 1;
}

// ---------------------------------------------------------------------------------------------------------------------
