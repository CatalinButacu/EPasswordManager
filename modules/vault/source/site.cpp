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
  struct Site
  {
    std::string host;
    bool https;
    unsigned port;
    bool ip;
  };

  // -------------------------------------------------------------------------------------------------------------------

  auto ascii_lower(char ch) -> char
  {
    return ch >= 'A' && ch <= 'Z' ? static_cast<char>(ch + ('a' - 'A')) : ch;
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto is_digit(char ch) -> bool
  {
    return ch >= '0' && ch <= '9';
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto is_hex(char ch) -> bool
  {
    return is_digit(ch) || (ch >= 'a' && ch <= 'f');
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto next_label(std::string_view& rest, char separator) -> std::string_view
  {
    const auto end = rest.find(separator);
    const auto label = rest.substr(0, end);
    rest = end == std::string_view::npos ? std::string_view{} : rest.substr(end + 1);
    return label;
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto normalize_host(std::string_view host) -> std::string
  {
    if (host.ends_with('.'))
    {
      host.remove_suffix(1);
    }
    if (host.empty() || host.size() > 253 || host.ends_with('.'))
    {
      return {};
    }
    for (auto rest = host; !rest.empty();)
    {
      const auto label = next_label(rest, '.');
      if (label.empty() || label.size() > 63)
      {
        return {};
      }
      if (!std::ranges::all_of(label,
                               [](char ch) -> bool
                               {
                                 ch = ascii_lower(ch);
                                 return (ch >= 'a' && ch <= 'z') || is_digit(ch) || ch == '-' || ch == '_';
                               }))
      {
        return {};
      }
    }
    std::string normalized{host};
    std::ranges::transform(normalized, normalized.begin(), ascii_lower);
    return normalized;
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto parse_number(std::string_view text, int base = 10) -> std::optional<std::uint32_t>
  {
    if (text.empty())
    {
      return {};
    }
    std::uint32_t value{};
    const auto end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, value, base);
    if (result.ec != std::errc{} || result.ptr != end)
    {
      return {};
    }
    return value;
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto ipv4_number(std::string_view label) -> std::optional<std::uint32_t>
  {
    if (label.starts_with("0x"))
    {
      label.remove_prefix(2);
      return label.empty() ? std::optional<std::uint32_t>{0} : parse_number(label, 16);
    }
    return parse_number(label, label.starts_with('0') ? 8 : 10);
  }

  // -------------------------------------------------------------------------------------------------------------------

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

  // -------------------------------------------------------------------------------------------------------------------

  auto is_ipv4(std::string_view host, bool embedded = false) -> bool
  {
    for (unsigned index = 0; index < 4; ++index)
    {
      const auto label = next_label(host, '.');
      if (embedded && label.size() > 1 && label.starts_with('0'))
      {
        return false;
      }
      const auto value = embedded ? parse_number(label) : ipv4_number(label);
      if (!value)
      {
        return false;
      }
      if (host.empty())
      {
        if (embedded)
        {
          return index == 3 && *value <= 255;
        }
        return *value < (std::uint64_t{1} << (8 * (4 - index)));
      }
      if (*value > 255)
      {
        return false;
      }
    }
    return false;
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto ipv6_groups(std::string_view part, bool allow_ipv4) -> std::optional<unsigned>
  {
    if (part.starts_with(':') || part.ends_with(':'))
    {
      return {};
    }
    unsigned count = 0;
    while (!part.empty())
    {
      const auto group = next_label(part, ':');
      if (allow_ipv4 && part.empty() && group.contains('.'))
      {
        if (!group.ends_with('.') && is_ipv4(group, true))
        {
          return count + 2;
        }
        return {};
      }
      if (group.empty() || group.size() > 4 || !std::ranges::all_of(group, is_hex))
      {
        return {};
      }
      ++count;
    }
    return count;
  }

  // -------------------------------------------------------------------------------------------------------------------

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

  // -------------------------------------------------------------------------------------------------------------------

  auto default_port(bool https) -> unsigned
  {
    return https ? 443 : 80;
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto parse_site(std::string_view url, bool allow_missing_scheme) -> std::optional<Site>
  {
    const auto first_delimiter = url.find_first_of("/?#");
    const auto scheme_end = url.find("://");
    bool https = true;
    if (scheme_end != std::string_view::npos && first_delimiter == scheme_end + 1)
    {
      std::string scheme{url.substr(0, scheme_end)};
      std::ranges::transform(scheme, scheme.begin(), ascii_lower);
      https = scheme == "https";
      if (!https && scheme != "http")
      {
        return {};
      }
      url.remove_prefix(scheme_end + 3);
    }
    else if (!allow_missing_scheme)
    {
      return {};
    }

    auto authority = url.substr(0, url.find_first_of("/?#"));
    if (std::ranges::any_of(authority,
                            [](unsigned char ch) -> bool { return ch <= ' ' || ch >= 127 || ch == '@' || ch == '\\'; }))
    {
      return {};
    }

    Site site{.host = {}, .https = https, .port = default_port(https), .ip = false};
    if (authority.starts_with('['))
    {
      const auto close = authority.find(']');
      if (close == std::string_view::npos)
      {
        return {};
      }
      site.host = authority.substr(0, close + 1);
      std::ranges::transform(site.host, site.host.begin(), ascii_lower);
      const auto address = std::string_view{site.host}.substr(1, close - 1);
      if (!is_ipv6(address))
      {
        return {};
      }
      site.ip = true;
      authority.remove_prefix(close + 1);
    }
    else
    {
      const auto colon = authority.find(':');
      site.host = normalize_host(authority.substr(0, colon));
      if (site.host.empty())
      {
        return {};
      }
      site.ip = ends_in_number(site.host);
      if (site.ip && !is_ipv4(site.host))
      {
        return {};
      }
      authority = colon == std::string_view::npos ? std::string_view{} : authority.substr(colon);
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

  // -------------------------------------------------------------------------------------------------------------------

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
        matched = parent.empty() || std::ranges::binary_search(exact_suffixes, suffix) ||
                  std::ranges::binary_search(wildcard_suffixes, parent);
      }
      previous = suffix;
      suffix = parent;
    }
    return answer;
  }
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::vault::registrable_domain(std::string_view host) -> std::string
{
  const auto normalized = normalize_host(host);
  if (normalized.empty() || ends_in_number(normalized))
  {
    return {};
  }
  return std::string{domain_of(normalized)};
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::vault::match_site(std::span<const Entry> entries, std::string_view page_url) -> std::vector<const Entry*>
{
  const auto page = parse_site(page_url, false);
  if (!page)
  {
    return {};
  }
  const auto domain = page->ip ? std::string_view{} : domain_of(page->host);
  std::vector<const Entry*> exact;
  std::vector<const Entry*> related;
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
    else if (!domain.empty() && !saved->ip && domain_of(saved->host) == domain)
    {
      related.push_back(&entry);
    }
  }
  exact.insert(exact.end(), related.begin(), related.end());
  return exact;
}

// ---------------------------------------------------------------------------------------------------------------------
