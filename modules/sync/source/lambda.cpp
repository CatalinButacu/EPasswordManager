module;

#include <cstdint>
#include <exception>
#include <expected>
#include <new>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

#include <nlohmann/json.hpp>

module epm.sync;

import epm.crypto;

// -------------------------------------------------------------------------------------------------

namespace
{
  using nlohmann::json;
  using EventRequest = std::expected<epm::sync::HttpRequest, std::errc>;

  auto header_name(std::string name) -> std::string
  {
    for (auto& ch : name)
    {
      if (ch >= 'A' && ch <= 'Z')
      {
        ch = static_cast<char>(ch + ('a' - 'A'));
      }
    }
    return name;
  }

  // -----------------------------------------------------------------------------------------------

  auto read_headers(const json& event, epm::sync::HttpRequest& request) -> void
  {
    const auto headers = event.find("headers");
    if (headers == event.end())
    {
      return;
    }

    for (const auto& [key, value] : headers->get_ref<const json::object_t&>())
    {
      auto name = header_name(key);
      request.headers.emplace(std::move(name), value.get<std::string>());
    }
  }

  // -----------------------------------------------------------------------------------------------

  auto read_body(const json& event, std::string& body) -> bool
  {
    const auto field = event.find("body");
    const auto end = event.end();
    if (field != end && !field->is_null())
    {
      body = field->get<std::string>();
    }
    if (!event.value("isBase64Encoded", false))
    {
      return true;
    }

    const auto decoded = epm::crypto::from_base64(body);
    if (!decoded)
    {
      return false;
    }
    if (!decoded->empty())
    {
      body.assign(reinterpret_cast<const char*>(decoded->data()), decoded->size());
    }
    return true;
  }
}

// -------------------------------------------------------------------------------------------------

auto epm::sync::request_from_event(std::string_view event_json, std::int64_t now)
    -> EventRequest
try
{
  const auto event = json::parse(event_json);
  HttpRequest request;
  const auto& context = event.at("requestContext");
  const auto& http = context.at("http");
  const auto& method = http.at("method");
  request.method = method.get<std::string>();
  const auto& path = event.at("rawPath");
  request.path = path.get<std::string>();

  const bool missing_method = request.method.empty();
  if (missing_method || request.path.empty())
  {
    return std::unexpected(std::errc::invalid_argument);
  }
  request.now = now;

  read_headers(event, request);
  if (!read_body(event, request.body))
  {
    return std::unexpected(std::errc::invalid_argument);
  }
  return request;
}
catch (const nlohmann::json::exception&)
{
  return std::unexpected(std::errc::invalid_argument);
}
catch (const std::bad_alloc&)
{
  return std::unexpected(std::errc::not_enough_memory);
}
catch (const std::length_error&)
{
  return std::unexpected(std::errc::value_too_large);
}

// -------------------------------------------------------------------------------------------------

auto epm::sync::response_to_event(const HttpResponse& response) -> std::string
try
{
  const json envelope{{"statusCode", response.status},
                      {"headers", response.headers},
                      {"body", response.body},
                      {"isBase64Encoded", false}};
  return envelope.dump();
}
catch (const std::exception&)
{
  return {};
}
