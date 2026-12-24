module;

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

module epm.vault;

import :suffixes;

namespace
{
  using ParsedNumber = std::optional<std::uint32_t>;
  using MatchedEntries = std::vector<const epm::vault::Entry*>;

  struct Site
  {
    std::string host;
    bool https;
    unsigned port;
    bool ip;
  };

  // -----------------------------------------------------------------------------------------------

  auto ascii_lower(char ch) -> char
  {
    return ch >= 'A' && ch <= 'Z' ? static_cast<char>(ch + ('a' - 'A')) : ch;
  }

  // -----------------------------------------------------------------------------------------------

  auto is_digit(char ch) -> bool
  {
    return ch >= '0' && ch <= '9';
  }

  // -----------------------------------------------------------------------------------------------

  auto is_hex(char ch) -> bool
  {
    return is_digit(ch) || (ch >= 'a' && ch <= 'f');
  }

  // -----------------------------------------------------------------------------------------------

  auto next_label(std::string_view& rest, char separator) -> std::string_view
  {
    const auto end = rest.find(separator);
    const auto label = rest.substr(0, end);
    rest = end == std::string_view::npos ? std::string_view{} : rest.substr(end + 1);
    return label;
  }

  // -----------------------------------------------------------------------------------------------

  auto is_host_character(char ch) -> bool
  {
    ch = ascii_lower(ch);
    return (ch >= 'a' && ch <= 'z') || is_digit(ch) || ch == '-' || ch == '_';
  }

  // -----------------------------------------------------------------------------------------------

  auto is_host_label(std::string_view label) -> bool
  {
    if (label.empty())
    {
      return false;
    }
    const auto length = label.size();
    return length <= 63 && std::ranges::all_of(label, is_host_character);
  }

  // -----------------------------------------------------------------------------------------------

  auto normalize_host(std::string_view host) -> std::string
  {
    if (host.ends_with('.'))
    {
      host.remove_suffix(1);
    }
    if (host.empty())
    {
      return {};
    }
    const auto length = host.size();
    if (length > 253 || host.ends_with('.'))
    {
      return {};
    }

    for (auto rest = host; !rest.empty();)
    {
      const auto label = next_label(rest, '.');
      if (!is_host_label(label))
      {
        return {};
      }

    }
    std::string normalized{host};
    std::ranges::transform(normalized, normalized.begin(), ascii_lower);
    return normalized;
  }

  // -----------------------------------------------------------------------------------------------

  auto parse_number(std::string_view text, int base = 10) -> ParsedNumber
  {
    if (text.empty())
    {
      return {};
    }

    std::uint32_t value{};
    const auto* data = text.data();
    const auto* end = data + text.size();
    const auto result = std::from_chars(data, end, value, base);
    if (result.ec != std::errc{} || result.ptr != end)
    {
      return {};
    }
    return value;
  }

  // -----------------------------------------------------------------------------------------------

  auto ipv4_number(std::string_view label) -> ParsedNumber
  {
    if (label.starts_with("0x"))
    {
      label.remove_prefix(2);
      if (label.empty())
      {
        return 0;
      }
      return parse_number(label, 16);
    }
    return parse_number(label, label.starts_with('0') ? 8 : 10);
  }

  // -----------------------------------------------------------------------------------------------

  auto ends_in_number(std::string_view host) -> bool
  {
    const auto dot = host.rfind('.');
    const auto last = dot == std::string_view::npos ? host : host.substr(dot + 1);
    if (last.starts_with("0x"))
    {
      return std::ranges::all_of(last.substr(2), is_hex);
    }
    return std::ranges::all_of(last, is_digit);
  }

  // -----------------------------------------------------------------------------------------------

  auto valid_final_ipv4_number(std::uint32_t value, unsigned index, bool embedded) -> bool
  {
    if (embedded)
    {
      return index == 3 && value <= 255;
    }
    return value < (std::uint64_t{1} << (8 * (4 - index)));
  }

  // -----------------------------------------------------------------------------------------------

  auto parse_ipv4_label(std::string_view label, bool embedded) -> ParsedNumber
  {
    if (!embedded)
    {
      return ipv4_number(label);
    }

    const auto length = label.size();
    if (length > 1 && label.starts_with('0'))
    {
      return {};
    }
    return parse_number(label);
  }

  // -----------------------------------------------------------------------------------------------

  auto is_ipv4(std::string_view host, bool embedded = false) -> bool
  {
    for (unsigned index = 0; index < 4; ++index)
    {
      const auto label = next_label(host, '.');
      const auto value = parse_ipv4_label(label, embedded);
      if (!value)
      {
        return false;
      }

      if (host.empty())
      {
        return valid_final_ipv4_number(*value, index, embedded);
      }
      if (*value > 255)
      {
        return false;
      }
    }
    return false;
  }

  // -----------------------------------------------------------------------------------------------

  auto is_embedded_ipv4(std::string_view group) -> bool
  {
    const auto trailing_dot = group.ends_with('.');
    return !trailing_dot && is_ipv4(group, true);
  }

  // -----------------------------------------------------------------------------------------------

  auto is_ipv6_group(std::string_view group) -> bool
  {
    if (group.empty())
    {
      return false;
    }
    const auto length = group.size();
    return length <= 4 && std::ranges::all_of(group, is_hex);
  }

  // -----------------------------------------------------------------------------------------------

  auto ipv6_groups(std::string_view part, bool allow_ipv4) -> std::optional<unsigned>
  {
    const auto starts_with_colon = part.starts_with(':');
    if (starts_with_colon || part.ends_with(':'))
    {
      return {};
    }

    unsigned count = 0;
    while (!part.empty())
    {
      const auto group = next_label(part, ':');
      const auto last_group = part.empty();
      if (allow_ipv4 && last_group && group.contains('.'))
      {
        return is_embedded_ipv4(group) ? std::optional{count + 2} : std::nullopt;
      }

      if (!is_ipv6_group(group))
      {
        return {};
      }
      ++count;
    }
    return count;
  }

  // -----------------------------------------------------------------------------------------------

  auto is_ipv6(std::string_view address) -> bool
  {
    const auto compressed = address.find("::");
    if (compressed == std::string_view::npos)
    {
      return ipv6_groups(address, true) == 8;
    }
    const auto left = ipv6_groups(address.substr(0, compressed), false);
    const auto right = ipv6_groups(address.substr(compressed + 2), true);
    return left && right && *left + *right < 8;
  }

  // -----------------------------------------------------------------------------------------------

  auto default_port(bool https) -> unsigned
  {
    return https ? 443 : 80;
  }

  // -----------------------------------------------------------------------------------------------

  auto read_scheme(std::string_view& url, bool allow_missing_scheme) -> std::optional<bool>
  {
    const auto first_delimiter = url.find_first_of("/?#");
    const auto scheme_end = url.find("://");
    if (scheme_end != std::string_view::npos && first_delimiter == scheme_end + 1)
    {
      std::string scheme{url.substr(0, scheme_end)};
      std::ranges::transform(scheme, scheme.begin(), ascii_lower);

      const bool https = scheme == "https";
      if (!https && scheme != "http")
      {
        return {};
      }
      url.remove_prefix(scheme_end + 3);
      return https;
    }
    if (!allow_missing_scheme)
    {
      return {};
    }
    return true;
  }

  // -----------------------------------------------------------------------------------------------

  auto is_invalid_authority_character(unsigned char ch) -> bool
  {
    return ch <= ' ' || ch >= 127 || ch == '@' || ch == '\\';
  }

  // -----------------------------------------------------------------------------------------------

  auto read_ipv6_host(std::string_view& authority, Site& site) -> bool
  {
    const auto close = authority.find(']');
    if (close == std::string_view::npos)
    {
      return false;
    }

    site.host = authority.substr(0, close + 1);
    std::ranges::transform(site.host, site.host.begin(), ascii_lower);
    const auto address = std::string_view{site.host}.substr(1, close - 1);
    if (!is_ipv6(address))
    {
      return false;
    }
    site.ip = true;
    authority.remove_prefix(close + 1);
    return true;
  }

  // -----------------------------------------------------------------------------------------------

  auto read_host(std::string_view& authority, Site& site) -> bool
  {
    if (authority.starts_with('['))
    {
      return read_ipv6_host(authority, site);
    }

    const auto colon = authority.find(':');
    site.host = normalize_host(authority.substr(0, colon));
    if (site.host.empty())
    {
      return false;
    }

    site.ip = ends_in_number(site.host);
    if (site.ip && !is_ipv4(site.host))
    {
      return false;
    }
    authority = colon == std::string_view::npos ? std::string_view{} : authority.substr(colon);
    return true;
  }

  // -----------------------------------------------------------------------------------------------

  auto parse_site(std::string_view url, bool allow_missing_scheme) -> std::optional<Site>
  {
    const auto https = read_scheme(url, allow_missing_scheme);
    if (!https)
    {
      return {};
    }

    auto authority = url.substr(0, url.find_first_of("/?#"));
    if (std::ranges::any_of(authority, is_invalid_authority_character))
    {
      return {};
    }

    Site site{.host = {}, .https = *https, .port = default_port(*https), .ip = false};
    if (!read_host(authority, site))
    {
      return {};
    }

    if (!authority.empty())
    {
      if (!authority.starts_with(':'))
      {
        return {};
      }
      const auto port = parse_number(authority.substr(1));
      if (!port || *port > 65535)
      {
        return {};
      }
      site.port = *port;
    }
    return site;
  }

  // -----------------------------------------------------------------------------------------------

  auto matches_public_suffix(std::string_view suffix, std::string_view parent) -> bool
  {
    using namespace epm::vault::detail;

    if (parent.empty())
    {
      return true;
    }
    const auto exact = std::ranges::binary_search(exact_suffixes, suffix);
    return exact || std::ranges::binary_search(wildcard_suffixes, parent);
  }

  // -----------------------------------------------------------------------------------------------

  auto domain_of(std::string_view host) -> std::string_view
  {
    using namespace epm::vault::detail;

    std::string_view answer;
    std::string_view previous;
    bool matched = false;
    for (auto suffix = host; !suffix.empty();)
    {
      auto parent = suffix;
      next_label(parent, '.');
      if (std::ranges::binary_search(exception_suffixes, suffix))
      {
        return suffix;
      }

      if (!matched)
      {
        answer = previous;
        matched = matches_public_suffix(suffix, parent);
      }
      previous = suffix;
      suffix = parent;
    }
    return answer;
  }

  // -----------------------------------------------------------------------------------------------

  auto is_related_site(const Site& saved, std::string_view domain) -> bool
  {
    const auto has_domain = !domain.empty();
    return has_domain && !saved.ip && domain_of(saved.host) == domain;
  }
}

// -------------------------------------------------------------------------------------------------

auto epm::vault::registrable_domain(std::string_view host) -> std::string
{
  const auto normalized = normalize_host(host);
  const auto empty = normalized.empty();
  if (empty || ends_in_number(normalized))
  {
    return {};
  }
  return std::string{domain_of(normalized)};
}

// -------------------------------------------------------------------------------------------------

auto epm::vault::match_site(std::span<const Entry> entries, std::string_view page_url)
    -> MatchedEntries
{
  const auto page = parse_site(page_url, false);
  if (!page)
  {
    return {};
  }

  const auto domain = page->ip ? std::string_view{} : domain_of(page->host);
  MatchedEntries exact;
  MatchedEntries related;
  for (const auto& entry : entries)
  {
    if (entry.deleted)
    {
      continue;
    }

    const auto saved = parse_site(entry.url, true);
    if (!saved || (saved->https && !page->https))
    {
      continue;
    }
    if (saved->port != default_port(saved->https) && saved->port != page->port)
    {
      continue;
    }

    if (saved->host == page->host)
    {
      exact.push_back(&entry);
    }
    else if (is_related_site(*saved, domain))
    {
      related.push_back(&entry);
    }
  }

  exact.insert(exact.end(), related.begin(), related.end());
  return exact;
}

// -------------------------------------------------------------------------------------------------
