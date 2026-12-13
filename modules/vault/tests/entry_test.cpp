#include <epm/vault/entry.hpp>
#include <epm/vault/version.hpp>

#include <algorithm>
#include <cstddef>
#include <print>
#include <string_view>

using epm::vault::Entry;
using epm::vault::EntryId;

static_assert(!epm::vault::version.empty());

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

  auto new_entry_has_defaults() -> bool
  {
    constexpr std::string_view password = "hunter2";
    const Entry entry{.title = "Bank", .password = {password.begin(), password.end()}};
    return check(entry.title == "Bank", "title set") && check(entry.username.empty(), "username empty") &&
           check(std::string_view{entry.password.data(), entry.password.size()} == password, "password set") &&
           check(!entry.deleted, "not deleted");
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto ids_are_random() -> bool
  {
    auto first = epm::vault::new_entry_id();
    auto second = epm::vault::new_entry_id();
    const auto not_zero = [](const EntryId& id) -> bool
    {
      return std::ranges::any_of(id, [](std::byte b) -> bool { return b != std::byte{0}; });
    };
    return check(first && second, "id created") && check(not_zero(*first), "id not zero") &&
           check(*first != *second, "ids differ");
  }
}

// ---------------------------------------------------------------------------------------------------------------------

auto main() -> int
{
  const bool ok = new_entry_has_defaults() && ids_are_random();
  return ok ? 0 : 1;
}

// ---------------------------------------------------------------------------------------------------------------------
