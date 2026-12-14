#include <epm/vault/entry.hpp>
#include <epm/vault/version.hpp>

#include <algorithm>
#include <cstddef>
#include <string_view>

#include <catch2/catch_test_macros.hpp>

using epm::vault::Entry;

// ---------------------------------------------------------------------------------------------------------------------

static_assert(!epm::vault::version.empty());

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("entry keeps designated fields")
{
  constexpr std::string_view password = "hunter2";
  const Entry entry{.title = "Bank", .password = {password.begin(), password.end()}};
  const std::string_view stored{entry.password.data(), entry.password.size()};
  CHECK(entry.title == "Bank");
  CHECK(entry.username.empty());
  CHECK(stored == password);
  CHECK_FALSE(entry.deleted);
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("entry ids are random")
{
  const auto first = epm::vault::new_entry_id();
  const auto second = epm::vault::new_entry_id();
  REQUIRE(first.has_value());
  REQUIRE(second.has_value());

  const auto is_set = [](std::byte b) -> bool
  {
    return b != std::byte{0};
  };
  CHECK(std::ranges::any_of(*first, is_set));
  CHECK(*first != *second);
}

// ---------------------------------------------------------------------------------------------------------------------
