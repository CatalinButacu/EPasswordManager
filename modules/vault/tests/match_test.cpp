#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>

import epm.vault;

using epm::vault::Entry;
using epm::vault::host_of;
using epm::vault::match_window;

// ---------------------------------------------------------------------------------------------------------------------

static_assert(host_of("https://www.bank.com/login?x=1") == "bank.com");
static_assert(host_of("http://mail.example.org:8080/inbox") == "mail.example.org");
static_assert(host_of("bank.com") == "bank.com");
static_assert(host_of("").empty());

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("window title matches entry title or host, ignoring case")
{
  std::vector<Entry> entries;
  entries.push_back(Entry{.title = "Steam"});
  entries.push_back(Entry{.title = "Bank", .url = "https://www.mybank.com/login"});
  entries.push_back(Entry{.title = "Mail", .url = "https://mail.example.org"});

  const auto steam = match_window(entries, "STEAM Login");
  REQUIRE(steam.size() == 1);
  CHECK(steam.front()->title == "Steam");

  const auto bank = match_window(entries, "Sign in - mybank.com - Microsoft Edge");
  REQUIRE(bank.size() == 1);
  CHECK(bank.front()->title == "Bank");

  CHECK(match_window(entries, "Notepad").empty());
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("several entries can match and deleted ones never do")
{
  std::vector<Entry> entries;
  entries.push_back(Entry{.title = "Mail"});
  entries.push_back(Entry{.title = "Work", .url = "https://mail.example.org"});
  entries.push_back(Entry{.title = "Mail old", .deleted = true});

  const auto found = match_window(entries, "Mail - mail.example.org");
  CHECK(found.size() == 2);
}

// ---------------------------------------------------------------------------------------------------------------------
