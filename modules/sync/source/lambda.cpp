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

// ---------------------------------------------------------------------------------------------------------------------

auto epm::sync::request_from_event(std::string_view event_json, std::int64_t now)
    -> std::expected<HttpRequest, std::errc>
try
{
  using nlohmann::json;
  const auto event = json::parse(event_json);
  HttpRequest request;
  request.method = event.at("requestContext").at("http").at("method").get<std::string>();
  request.path = event.at("rawPath").get<std::string>();
  if (request.method.empty() || request.path.empty())
  {
    return std::unexpected(std::errc::invalid_argument);
  }
  request.now = now;

  if (const auto headers = event.find("headers"); headers != event.end())
  {
    for (const auto& [key, value] : headers->get_ref<const json::object_t&>())
    {
      auto name = key;
      for (auto& ch : name)
      {
        if (ch >= 'A' && ch <= 'Z')
        {
          ch = static_cast<char>(ch + ('a' - 'A'));
        }
      }
      request.headers.emplace(std::move(name), value.get<std::string>());
    }
  }

  if (const auto body = event.find("body"); body != event.end() && !body->is_null())
  {
    request.body = body->get<std::string>();
  }
  if (event.value("isBase64Encoded", false))
  {
    const auto decoded = epm::crypto::from_base64(request.body);
    if (!decoded)
    {
      return std::unexpected(std::errc::invalid_argument);
    }
    if (!decoded->empty())
    {
      request.body.assign(reinterpret_cast<const char*>(decoded->data()), decoded->size());
    }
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

// ---------------------------------------------------------------------------------------------------------------------

auto epm::sync::response_to_event(const HttpResponse& response) -> std::string
try
{
  return nlohmann::json{{"statusCode", response.status},
                        {"headers", response.headers},
                        {"body", response.body},
                        {"isBase64Encoded", false}}
      .dump();
}
catch (const std::exception&)
{
  return {};
}
