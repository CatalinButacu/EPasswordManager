#include <algorithm>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>

import epm.vault;

using epm::vault::Entry;
using epm::vault::match_site;
using epm::vault::registrable_domain;

// -------------------------------------------------------------------------------------------------

namespace
{
  using SiteMatches = std::vector<const Entry*>;

  auto unquote(std::string_view value) -> std::string_view
  {
    if (value == "null")
    {
      return {};
    }
    REQUIRE(value.size() >= 2);
    REQUIRE(value.starts_with('\''));
    REQUIRE(value.ends_with('\''));
    return value.substr(1, value.size() - 2);
  }

  // -----------------------------------------------------------------------------------------------

  auto check_suffix_vector(std::string_view line, std::string_view prefix) -> void
  {
    const auto prefix_size = prefix.size();
    const std::string_view args{line.data() + prefix_size, line.size() - prefix_size};
    const auto comma = args.find(", ");
    REQUIRE(comma != std::string_view::npos);
    REQUIRE(args.ends_with(");"));

    const auto input = unquote(args.substr(0, comma));
    auto expected = unquote(args.substr(comma + 2, args.size() - comma - 4));
    if (std::ranges::any_of(input, [](unsigned char ch) -> bool { return ch >= 128; }))
    {
      expected = {};
    }
    CHECK(registrable_domain(input) == expected);
  }

  // -----------------------------------------------------------------------------------------------

  auto check_nonregistrable_host(const char* host) -> void
  {
    CAPTURE(host);
    const auto domain = registrable_domain(host);
    CHECK(domain.empty());
  }

  // -----------------------------------------------------------------------------------------------

  auto check_nonregistrable_hosts() -> void
  {
    for (const auto host : {"127.0.0.1", "127.1", "0x7f.1", "[2001:DB8::1]", "::1", "localhost",
                            "printer", "a..bank.com", "bank.com..", "bank.com:443"})
    {
      check_nonregistrable_host(host);
    }
  }

  // -----------------------------------------------------------------------------------------------

  auto check_invalid_saved_ip_address(const char* url) -> void
  {
    CAPTURE(url);
    const std::vector<Entry> invalid{{.url = url}};
    const auto page = std::string{"https://"} + url;
    const auto matches = match_site(invalid, page);
    CHECK(matches.empty());
  }

  // -----------------------------------------------------------------------------------------------

  auto check_invalid_saved_ip_addresses() -> void
  {
    for (const auto url : {"[2001:::1]", "[1::2::3]", "[::ffff:192.0.2.01]", "[::ffff:192.0.2.1.]",
                           "[2001:db8::1]bad", "[1:2:3:4:5:6:7]", "[1:2:3:4:5:6:7:8::]",
                           "256.1.2.3", "127.0.0.1.2", "[::1%25eth0]"})
    {
      check_invalid_saved_ip_address(url);
    }
  }
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("registrable domains follow the public suffix test vectors")
{
  std::ifstream vectors{EPM_PSL_TEST_FILE};
  REQUIRE(vectors.is_open());
  constexpr std::string_view prefix = "checkPublicSuffix(";
  unsigned count = 0;

  for (std::string line; std::getline(vectors, line);)
  {
    if (!line.starts_with(prefix))
    {
      continue;
    }
    CAPTURE(line);
    check_suffix_vector(line, prefix);
    ++count;
  }
  REQUIRE(vectors.eof());
  REQUIRE(count > 0);
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("site matching separates lookalikes and tenants")
{
  const std::vector<Entry> entries{{.url = "bank.com"},
                                   {.url = "a.co.uk"},
                                   {.url = "alice.github.io"},
                                   {.url = "https://bank.com:x@evil.com/"},
                                   {.url = "co.uk"}};

  for (const auto page : {"https://bank-login.com", "https://bank.com.evil.com",
                          "https://evilbank.com", "https://bank.com:x@evil.com/",
                          "https://evil.com/", "https://b.co.uk", "https://bob.github.io"})
  {
    CAPTURE(page);
    const auto matches = match_site(entries, page);
    CHECK(matches.empty());
  }

  CHECK(match_site(entries, "https://login.bank.com") == SiteMatches{&entries[0]});
  CHECK(match_site(entries, "https://login.alice.github.io") == SiteMatches{&entries[2]});
  CHECK(match_site(entries, "https://co.uk") == SiteMatches{&entries[4]});
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("site matching puts exact hosts first and preserves input order within each group")
{
  const std::vector<Entry> entries{{.url = "shop.bank.com"},
                                   {.url = "BANK.Com.:443/path"},
                                   {.url = "login.bank.com"},
                                   {.url = "bank.com?next=https://example.com"},
                                   {.url = "bank.com", .deleted = true},
                                   {}};
  const std::vector expected{&entries[1], &entries[3], &entries[0], &entries[2]};
  CHECK(match_site(entries, "HTTPS://BaNk.CoM./?x#y") == expected);
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("site matching rejects malformed page and saved authorities")
{
  const std::vector<Entry> entries{{.url = "bank.com"}};

  for (const auto url :
       {"", "bank.com", "//bank.com", "ftp://bank.com", "https:///bank.com",
        "https://bank.com:", "https://bank.com:+443", "https://bank.com:65536",
        "https://bank.com:443:443", "https://bank.com:443x", "https://bank.com :443",
        "https://bank.com\\evil.com/", "https://bank.com\t/", "https://bad..bank.com",
        "https://bank.com..", "https://bad\xC3\xA9.bank.com", "https://%62ank.com"})
  {
    CAPTURE(url);

    const auto matches = match_site(entries, url);
    CHECK(matches.empty());
  }

  for (const auto url :
       {"", "ftp://bank.com", "//bank.com", ".bank.com", "bank.com:", "bank.com\\x",
        "https://a..bank.com", "https://bank.com:abc", "bank.com@other.bank.com"})
  {
    CAPTURE(url);
    const std::vector<Entry> invalid{{.url = url}};
    const auto matches = match_site(invalid, "https://bank.com");
    CHECK(matches.empty());
  }
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("site matching respects protocol and explicit non-default ports")
{
  const std::vector<Entry> entries{{.url = "bank.com"},
                                   {.url = "https://bank.com:443"},
                                   {.url = "http://bank.com:80"},
                                   {.url = "https://bank.com:8443"},
                                   {.url = "http://bank.com:443"},
                                   {.url = "bank.com:8080"}};
  const std::vector implicit_https{&entries[0], &entries[1], &entries[2], &entries[4]};
  const std::vector alternate_https{&entries[0], &entries[1], &entries[2], &entries[3]};

  const std::vector port_8080{&entries[0], &entries[1], &entries[2], &entries[5]};
  CHECK(match_site(entries, "https://login.bank.com") == implicit_https);
  CHECK(match_site(entries, "https://bank.com:08443") == alternate_https);
  CHECK(match_site(entries, "https://bank.com:8080") == port_8080);
  CHECK(match_site(entries, "http://bank.com:8080") == SiteMatches{&entries[2]});
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("IP addresses and single-label hosts match only exactly")
{
  const std::vector<Entry> entries{{.url = "127.0.0.1"},
                                   {.url = "127.1"},
                                   {.url = "0x7f.1"},
                                   {.url = "[2001:DB8::1]:8443"},
                                   {.url = "[::ffff:192.0.2.1]"},
                                   {.url = "localhost"},
                                   {.url = "printer"}};

  CHECK(match_site(entries, "https://127.0.0.1.") == SiteMatches{&entries[0]});
  CHECK(match_site(entries, "https://127.1") == SiteMatches{&entries[1]});
  CHECK(match_site(entries, "https://0x7f.1") == SiteMatches{&entries[2]});
  CHECK(match_site(entries, "https://[2001:db8::1]:8443") == SiteMatches{&entries[3]});

  CHECK(match_site(entries, "https://[::FFFF:192.0.2.1]") == SiteMatches{&entries[4]});
  CHECK(match_site(entries, "https://LOCALHOST") == SiteMatches{&entries[5]});
  CHECK(match_site(entries, "https://printer") == SiteMatches{&entries[6]});

  for (const auto url : {"https://127.0.0.2", "https://x.127.0.0.1", "https://[2001:db8::1]",
                         "https://[2001:0db8::1]:8443", "https://[2001:db8::2]:8443",
                         "https://a.localhost", "https://a.printer"})
  {
    CAPTURE(url);
    const auto matches = match_site(entries, url);
    CHECK(matches.empty());
  }

  check_nonregistrable_hosts();
  check_invalid_saved_ip_addresses();
}

// -------------------------------------------------------------------------------------------------
