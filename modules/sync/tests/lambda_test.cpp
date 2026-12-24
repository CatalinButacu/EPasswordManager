#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <system_error>

#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

import epm.crypto;
import epm.sync;

// -------------------------------------------------------------------------------------------------

namespace
{
  namespace sync = epm::sync;
  namespace crypto = epm::crypto;
  using nlohmann::json;

  constexpr std::int64_t now = 1700000040;
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("sync Lambda event maps a GET and normalizes header names")
{
  const auto request = sync::request_from_event(R"({
    "version": "2.0",
    "rawPath": "/v1/vault",
    "rawQueryString": "example=1",
    "headers": {"X-EPM-Account": "account", "Accept": "application/json"},
    "requestContext": {"http": {"method": "GET", "path": "/v1/vault"}},
    "isBase64Encoded": false
  })",
                                                now);

  REQUIRE(request.has_value());
  CHECK(request->method == "GET");
  CHECK(request->path == "/v1/vault");
  CHECK(request->headers.size() == 2);
  CHECK(request->headers.at("x-epm-account") == "account");
  CHECK(request->headers.at("accept") == "application/json");
  CHECK(request->body.empty());
  CHECK(request->now == now);
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("sync Lambda event decodes base64 as exact body bytes")
{
  const auto request = sync::request_from_event(R"({
    "rawPath": "/v1/vault",
    "requestContext": {"http": {"method": "PUT"}},
    "body": "YQBi",
    "isBase64Encoded": true
  })",
                                                now);

  REQUIRE(request.has_value());
  CHECK(request->method == "PUT");
  CHECK(request->body == std::string("a\0b", 3));
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("sync Lambda event accepts a null body")
{
  const auto request = sync::request_from_event(R"({
    "rawPath": "/v1/vault",
    "headers": {},
    "body": null,
    "isBase64Encoded": false,
    "requestContext": {"http": {"method": "GET"}}
  })",
                                                7);
  REQUIRE(request.has_value());
  CHECK(request->body.empty());
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("sync Lambda rejects malformed events")
{
  std::string_view event = "{";
  SECTION("bad JSON")
  {
    event = "{";
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("missing raw path")
  {
    event = R"({"requestContext":{"http":{"method":"GET"}}})";
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("missing method")
  {
    event = R"({"rawPath":"/v1/vault","requestContext":{"http":{}}})";
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("bad base64")
  {
    event = R"({"rawPath":"/v1/vault","requestContext":{"http":{"method":"PUT"}},
      "body":"!!!!","isBase64Encoded":true})";
  }

  // -----------------------------------------------------------------------------------------------

  SECTION("non-string header")
  {
    event = R"({"rawPath":"/v1/vault","requestContext":{"http":{"method":"GET"}},
      "headers":{"Accept":1}})";
  }

  const auto request = sync::request_from_event(event, now);
  REQUIRE_FALSE(request.has_value());
  CHECK(request.error() == std::errc::invalid_argument);
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("sync Lambda serializes the HTTP response envelope")
{
  const sync::HttpResponse response{
      409, {{"content-type", "application/json"}}, R"({"revision":1})"};
  const auto event = json::parse(sync::response_to_event(response));
  CHECK(event.at("statusCode") == response.status);
  const json headers(response.headers);
  CHECK(event.at("headers") == headers);
  CHECK(event.at("body") == response.body);
  CHECK(event.at("isBase64Encoded") == false);
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("sync Lambda handles a signed account creation event")
{
  const auto keys = crypto::make_sign_keys();
  REQUIRE(keys.has_value());
  constexpr std::string_view invite = "AAAAAAAAAAAAAAAAAAAAAAAAAA";

  const json registration{{"device_key", crypto::to_base64(keys->public_key)}, {"invite", invite}};
  const auto body = registration.dump();
  const auto body_bytes = std::as_bytes(std::span(body));
  const auto signature =
      sync::sign_request(keys->secret.bytes(), "POST", "/v1/accounts", now, body_bytes);
  REQUIRE(signature.has_value());

  const json headers{{"X-EPM-Time", std::to_string(now)}, {"X-EPM-Signature", *signature}};
  const json event{{"rawPath", "/v1/accounts"},
                   {"requestContext", {{"http", {{"method", "POST"}}}}},
                   {"headers", headers},
                   {"body", body},
                   {"isBase64Encoded", false}};
  const auto request = sync::request_from_event(event.dump(), now);
  REQUIRE(request.has_value());

  sync::MemoryStore store;
  store.add_invite(crypto::to_hex(crypto::sha256(std::as_bytes(std::span(invite)))));
  const auto response = json::parse(sync::response_to_event(sync::handle(*request, store)));
  CHECK(response.at("statusCode") == 201);
}
