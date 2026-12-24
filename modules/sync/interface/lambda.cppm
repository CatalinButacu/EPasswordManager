module;

#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <system_error>

export module epm.sync:lambda;

import :server;

export namespace epm::sync
{
  inline namespace v0
  {
    [[nodiscard]] auto request_from_event(std::string_view event_json, std::int64_t now)
        -> std::expected<HttpRequest, std::errc>;

    // An empty string indicates serialization failed.
    [[nodiscard]] auto response_to_event(const HttpResponse& response) -> std::string;
  }
}
