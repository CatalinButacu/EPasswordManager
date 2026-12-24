module;

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>

export module epm.sync:protocol;

export namespace epm::sync
{
  inline namespace v0
  {
    inline constexpr std::size_t max_blob_bytes = 100 * 1024;
    inline constexpr std::int64_t max_clock_skew_seconds = 300;
    inline constexpr std::uint32_t max_requests_per_minute = 30;
    inline constexpr std::uint32_t max_new_accounts_per_day = 20;
    inline constexpr std::int64_t pairing_ttl_seconds = 600;
    inline constexpr std::string_view signing_label = "EPM-SYNC-1";

    [[nodiscard]] auto signing_message(std::string_view method, std::string_view path, std::int64_t time,
                                       std::span<const std::byte> body) -> std::string;

    [[nodiscard]] auto sign_request(std::span<const std::byte> secret_key, std::string_view method,
                                    std::string_view path, std::int64_t time, std::span<const std::byte> body)
        -> std::expected<std::string, std::errc>;

    [[nodiscard]] auto verify_request(std::span<const std::byte, 32> public_key, std::string_view method,
                                      std::string_view path, std::int64_t time, std::span<const std::byte> body,
                                      std::string_view signature_base64) -> bool;

    [[nodiscard]] auto make_id() -> std::expected<std::string, std::errc>;
    [[nodiscard]] auto make_pairing_code() -> std::expected<std::string, std::errc>;
    [[nodiscard]] auto normalize_pairing_code(std::string_view text) -> std::optional<std::string>;
  }
}
