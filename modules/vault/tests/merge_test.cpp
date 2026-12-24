#include <array>
#include <chrono>
#include <cstddef>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

import epm.crypto;
import epm.vault;

using epm::vault::Entry;
using epm::vault::merge;
using epm::vault::Vault;

// ---------------------------------------------------------------------------------------------------------------------

namespace
{
  auto entry(std::byte id, std::chrono::seconds changed, const char* title) -> Entry
  {
    return Entry{.id = {id}, .title = title, .changed = epm::vault::Timestamp{changed}};
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto tombstone(std::byte id, std::chrono::seconds changed) -> Entry
  {
    return Entry{.id = {id}, .changed = epm::vault::Timestamp{changed}, .deleted = true};
  }
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("merge keeps disjoint entries in vault order, including tombstones")
{
  using namespace std::chrono_literals;
  const Vault local{{entry(std::byte{4}, 1s, "Local first"), entry(std::byte{2}, 1s, "Local second")}};
  const Vault remote{{tombstone(std::byte{3}, 2s), entry(std::byte{1}, 1s, "Remote second")}};

  const auto result = merge(local, remote);
  const auto entries = result.vault.entries();
  REQUIRE(entries.size() == 4);
  CHECK(entries[0].title == "Local first");
  CHECK(entries[1].title == "Local second");
  CHECK(entries[2].id == remote.entries()[0].id);
  CHECK(entries[2].deleted);
  CHECK(entries[3].title == "Remote second");
  CHECK(result.from_remote == 2);
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("merge takes the newer version of an entry")
{
  using namespace std::chrono_literals;
  const Vault older{{entry(std::byte{1}, 1s, "Older")}};
  const Vault newer{{entry(std::byte{1}, 2s, "Newer")}};

  const auto remote_wins = merge(older, newer);
  REQUIRE(remote_wins.vault.entries().size() == 1);
  CHECK(remote_wins.vault.entries().front().title == "Newer");
  CHECK(remote_wins.from_remote == 1);

  const auto local_wins = merge(newer, older);
  REQUIRE(local_wins.vault.entries().size() == 1);
  CHECK(local_wins.vault.entries().front().title == "Newer");
  CHECK(local_wins.from_remote == 0);
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("merge uses timestamps before considering deletion")
{
  using namespace std::chrono_literals;
  const Vault before_delete{{entry(std::byte{1}, 1s, "Before")}};
  const Vault deleted{{tombstone(std::byte{1}, 2s)}};
  const Vault after_delete{{entry(std::byte{1}, 3s, "After")}};

  const auto delete_wins = merge(before_delete, deleted);
  REQUIRE(delete_wins.vault.entries().size() == 1);
  CHECK(delete_wins.vault.entries().front().deleted);
  CHECK(delete_wins.from_remote == 1);

  const auto edit_wins = merge(after_delete, deleted);
  REQUIRE(edit_wins.vault.entries().size() == 1);
  CHECK_FALSE(edit_wins.vault.entries().front().deleted);
  CHECK(edit_wins.vault.entries().front().title == "After");
  CHECK(edit_wins.from_remote == 0);
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("merge breaks timestamp ties by deletion before comparing content")
{
  using namespace std::chrono_literals;
  const Vault live{{entry(std::byte{1}, 2s, "Local")}};
  const Vault deleted{{tombstone(std::byte{1}, 2s)}};

  const auto remote_delete = merge(live, deleted);
  REQUIRE(remote_delete.vault.entries().size() == 1);
  CHECK(remote_delete.vault.entries().front().deleted);
  CHECK(remote_delete.from_remote == 1);

  const auto local_delete = merge(deleted, live);
  REQUIRE(local_delete.vault.entries().size() == 1);
  CHECK(local_delete.vault.entries().front().deleted);
  CHECK(local_delete.from_remote == 0);

  const auto both_deleted = merge(deleted, deleted);
  REQUIRE(both_deleted.vault.entries().size() == 1);
  CHECK(both_deleted.vault.entries().front().deleted);
  CHECK(both_deleted.from_remote == 0);
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("merge picks the same content in both directions when timestamps and deletion match")
{
  using namespace std::chrono_literals;
  auto a = entry(std::byte{1}, 2s, "Shared title");
  a.password = {'a'};
  auto b = a;
  b.password = {'b'};
  const Vault first{{a}};
  const Vault second{{b}};

  const auto forward = merge(first, second);
  const auto reverse = merge(second, first);
  REQUIRE(forward.vault.entries().size() == 1);
  REQUIRE(reverse.vault.entries().size() == 1);
  CHECK(forward.vault.entries().front().password == b.password);
  CHECK(reverse.vault.entries().front().password == b.password);
  CHECK(forward.from_remote == 1);
  CHECK(reverse.from_remote == 0);
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("merge is idempotent and agrees across orders")
{
  using namespace std::chrono_literals;
  auto edited = entry(std::byte{2}, 3s, "Edited");
  edited.username = "user";
  edited.url = "https://example.test";
  edited.password = {'p', 'w'};
  edited.notes = {'n'};
  edited.created = epm::vault::Timestamp{1s};
  const Vault a{{entry(std::byte{1}, 1s, "A only"), entry(std::byte{2}, 1s, "Old"), entry(std::byte{3}, 2s, "Live")}};
  const Vault b{{tombstone(std::byte{3}, 2s), entry(std::byte{4}, 1s, "B only"), edited}};

  const auto ab = merge(a, b);
  const auto ba = merge(b, a);
  const auto repeated = merge(ab.vault, b);
  const auto entries = ab.vault.entries();
  const auto repeated_entries = repeated.vault.entries();
  REQUIRE(entries.size() == 4);
  REQUIRE(ba.vault.entries().size() == entries.size());
  REQUIRE(repeated_entries.size() == entries.size());
  CHECK(repeated.from_remote == 0);
  CHECK(entries[1].password == edited.password);
  CHECK(entries[1].notes == edited.notes);

  for (std::size_t i = 0; i < entries.size(); ++i)
  {
    const auto& original = entries[i];
    const auto& again = repeated_entries[i];
    CHECK(again.id == original.id);
    CHECK(again.title == original.title);
    CHECK(again.username == original.username);
    CHECK(again.url == original.url);
    CHECK(again.password == original.password);
    CHECK(again.notes == original.notes);
    CHECK(again.created == original.created);
    CHECK(again.changed == original.changed);
    CHECK(again.deleted == original.deleted);

    const auto* reversed = ba.vault.find(original.id);
    REQUIRE(reversed != nullptr);
    CHECK(reversed->changed == original.changed);
    CHECK(reversed->deleted == original.deleted);
  }
}

// ---------------------------------------------------------------------------------------------------------------------
