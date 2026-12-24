module;

#include <cstddef>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

export module epm.crypto:encoding;

export namespace epm::crypto
{
  inline namespace v0
  {
    [[nodiscard]] auto to_hex(std::span<const std::byte> data) -> std::string;
    [[nodiscard]] auto to_base64(std::span<const std::byte> data) -> std::string;
    [[nodiscard]] auto from_base64(std::string_view text)
        -> std::expected<std::vector<std::byte>, std::errc>;
  }
}
