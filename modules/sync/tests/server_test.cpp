#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

import epm.crypto;
import epm.sync;

// ---------------------------------------------------------------------------------------------------------------------

namespace
{
  namespace sync = epm::sync;
  namespace crypto = epm::crypto;
  using nlohmann::json;

  constexpr std::int64_t start = 1700000040;
  constexpr std::string_view invite = "AAAA-AAAA-AAAA-AAAA-AAAA-AAAA-AA";
  constexpr std::string_view normalized_invite = "AAAAAAAAAAAAAAAAAAAAAAAAAA";

  struct Client
  {
    crypto::SignKeys keys;
    std::string account;
    std::string device;
  };

  // -------------------------------------------------------------------------------------------------------------------

  auto make_client() -> Client
  {
    auto keys = crypto::make_sign_keys();
    REQUIRE(keys.has_value());
    return {std::move(*keys), {}, {}};
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto signed_request(const Client& client, std::string method, std::string path, std::int64_t time,
                      std::string body = {}) -> sync::HttpRequest
  {
    const auto signature =
        sync::sign_request(client.keys.secret.bytes(), method, path, time, std::as_bytes(std::span(body)));
    REQUIRE(signature.has_value());

    sync::HttpRequest request{std::move(method), std::move(path), {}, std::move(body), time};
    request.headers.emplace("x-epm-time", std::to_string(time));
    request.headers.emplace("x-epm-signature", *signature);
    if (!client.account.empty())
    {
      request.headers.emplace("x-epm-account", client.account);
      request.headers.emplace("x-epm-device", client.device);
    }
    return request;
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto send(const sync::HttpRequest& request, sync::Store& store, int status) -> sync::HttpResponse
  {
    auto response = sync::handle(request, store);
    INFO(response.body);
    CHECK(response.headers.at("x-epm-server-time") == std::to_string(request.now));
    CHECK(response.headers.at("content-type") == "application/json");
    REQUIRE(response.status == status);
    return response;
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto seed_invite(sync::MemoryStore& store) -> void
  {
    store.add_invite(crypto::to_hex(crypto::sha256(std::as_bytes(std::span(normalized_invite)))));
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto account_request(const Client& client, std::int64_t time, std::string_view code = invite) -> sync::HttpRequest
  {
    json body{{"device_key", crypto::to_base64(client.keys.public_key)}};
    if (!code.empty())
    {
      body["invite"] = code;
    }
    return signed_request(client, "POST", "/v1/accounts", time, body.dump());
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto create_account(sync::MemoryStore& store, std::int64_t time = start - 1) -> Client
  {
    seed_invite(store);
    auto client = make_client();
    const auto response = send(account_request(client, time), store, 201);
    const auto ids = json::parse(response.body);
    client.account = ids.at("account").get<std::string>();
    client.device = ids.at("device").get<std::string>();
    return client;
  }
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("sync server requires an unused invite for each account")
{
  sync::MemoryStore store;
  seed_invite(store);
  const auto client = make_client();
  send(account_request(client, start, ""), store, 400);
  send(account_request(client, start, "BAAA-AAAA-AAAA-AAAA-AAAA-AAAA-AA"), store, 403);
  send(account_request(client, start, "aaaa aaaa aaaa aaaa aaaa aaaa aa"), store, 201);
  const auto second = make_client();
  send(account_request(second, start), store, 403);
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("sync server does not consume an invite with a bad signature")
{
  sync::MemoryStore store;
  seed_invite(store);
  const auto client = make_client();
  auto request = account_request(client, start);
  request.headers.at("x-epm-signature").clear();
  const auto rejected = send(request, store, 401);
  CHECK(json::parse(rejected.body).at("error") == "signature");

  send(account_request(client, start), store, 201);
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("sync server checks the signed since path and returns only a changed vault")
{
  sync::MemoryStore store;
  const auto client = create_account(store);
  const auto empty = send(signed_request(client, "GET", "/v1/vault/since/0", start), store, 204);
  CHECK(empty.body.empty());
  send(signed_request(client, "GET", "/v1/vault/since/1", start + 1), store, 404);
  send(signed_request(client, "PUT", "/v1/vault", start + 2, R"({"base":0,"blob":"AP8="})"), store, 200);
  const auto changed = send(signed_request(client, "GET", "/v1/vault/since/0", start + 3), store, 200);
  const auto vault = json::parse(changed.body);
  CHECK(vault.at("revision") == 1);
  CHECK(vault.at("blob") == "AP8=");

  auto unchanged = signed_request(client, "GET", "/v1/vault/since/1", start + 4);
  unchanged.path.back() = '0';
  send(unchanged, store, 401);
  unchanged.path.back() = '1';
  CHECK(send(unchanged, store, 204).body.empty());
  send(signed_request(client, "GET", "/v1/vault/since/18446744073709551616", start + 5), store, 400);
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("sync server stores the exact blob and enforces vault revisions")
{
  sync::MemoryStore store;
  const auto client = create_account(store);
  send(signed_request(client, "GET", "/v1/vault", start), store, 404);

  const json wrong_base{{"base", 1}, {"blob", "AP8="}};
  const auto empty_conflict =
      send(signed_request(client, "PUT", "/v1/vault", start + 1, wrong_base.dump()), store, 409);
  CHECK(json::parse(empty_conflict.body).at("revision") == 0);

  const json upload{{"base", 0}, {"blob", "AP8="}};
  const auto put = send(signed_request(client, "PUT", "/v1/vault", start + 2, upload.dump()), store, 200);
  CHECK(json::parse(put.body).at("revision") == 1);

  const auto get = send(signed_request(client, "GET", "/v1/vault", start + 3), store, 200);
  const auto vault = json::parse(get.body);
  CHECK(vault.at("revision") == 1);
  CHECK(vault.at("blob") == "AP8=");

  const auto conflict = send(signed_request(client, "PUT", "/v1/vault", start + 4, upload.dump()), store, 409);
  CHECK(json::parse(conflict.body).at("revision") == 1);
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("sync server rejects altered, skewed and replayed requests")
{
  sync::MemoryStore store;
  const auto client = create_account(store);
  auto tampered = signed_request(client, "PUT", "/v1/vault", start, R"({"base":0,"blob":"AA=="})");
  tampered.body[tampered.body.find('0')] = '1';
  send(tampered, store, 401);

  auto skewed = signed_request(client, "GET", "/v1/vault", start + 301);
  skewed.now = start;
  const auto clock = send(skewed, store, 401);
  CHECK(json::parse(clock.body).at("error") == "clock");

  const auto valid = signed_request(client, "GET", "/v1/vault", start);
  send(valid, store, 404);
  const auto replay = send(valid, store, 401);
  CHECK(json::parse(replay.body).at("error") == "replay");
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("sync server rejects invalid vault uploads")
{
  sync::MemoryStore store;
  const auto client = create_account(store);
  const std::vector<std::byte> bytes(sync::max_blob_bytes + 1);
  const json oversized{{"base", 0}, {"blob", crypto::to_base64(bytes)}};
  send(signed_request(client, "PUT", "/v1/vault", start, oversized.dump()), store, 413);
  send(signed_request(client, "PUT", "/v1/vault", start + 1, R"({"base":0,"blob":"!"})"), store, 400);
  send(signed_request(client, "PUT", "/v1/vault", start + 2, "{"), store, 400);
  send(signed_request(client, "PUT", "/v1/vault", start + 3, R"({"base":0})"), store, 400);
  send(signed_request(client, "PUT", "/v1/vault", start + 4, R"({"base":-1,"blob":"AA=="})"), store, 400);
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("sync server limits each device to 30 requests per minute")
{
  sync::MemoryStore store;
  const auto client = create_account(store);
  for (std::int64_t offset = 0; offset < 30; ++offset)
  {
    send(signed_request(client, "GET", "/v1/devices", start + offset), store, 200);
  }
  auto request = signed_request(client, "GET", "/v1/devices", start + 30);
  send(request, store, 429);
  request.now = start + 60;
  send(request, store, 200);
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("sync server pairs devices once, expires codes, and revokes devices")
{
  sync::MemoryStore store;
  const auto first = create_account(store);
  auto second = make_client();
  send(signed_request(first, "PUT", "/v1/vault", start, R"({"base":0,"blob":"AA=="})"), store, 200);

  const auto pairing = send(signed_request(first, "POST", "/v1/pairing", start + 1), store, 201);
  auto code = json::parse(pairing.body).at("code").get<std::string>();
  for (auto& ch : code)
  {
    if (ch >= 'A' && ch <= 'Z')
    {
      ch = static_cast<char>(ch - 'A' + 'a');
    }
    else if (ch == '-')
    {
      ch = ' ';
    }
  }

  json registration{{"code", code}, {"device_key", crypto::to_base64(second.keys.public_key)}};
  const auto joined = send(signed_request(second, "POST", "/v1/devices", start + 2, registration.dump()), store, 201);
  auto reuse = send(signed_request(second, "POST", "/v1/devices", start + 3, registration.dump()), store, 401);
  CHECK(json::parse(reuse.body).at("error") == "pairing");

  const auto ids = json::parse(joined.body);
  second.account = ids.at("account").get<std::string>();
  second.device = ids.at("device").get<std::string>();
  CHECK(second.account == first.account);
  const auto vault = send(signed_request(second, "GET", "/v1/vault", start + 4), store, 200);
  CHECK(json::parse(vault.body).at("blob") == "AA==");

  const auto listed = send(signed_request(first, "GET", "/v1/devices", start + 5), store, 200);
  const auto devices = json::parse(listed.body);
  REQUIRE(devices.size() == 2);
  for (const auto& device : devices)
  {
    const auto is_first = device.at("device") == first.device;
    CHECK(device.at("device") == (is_first ? first.device : second.device));
    CHECK(device.at("added") == (is_first ? start - 1 : start + 2));
  }

  const auto path = "/v1/devices/" + second.device;
  const auto removed = send(signed_request(first, "DELETE", path, start + 6), store, 204);
  CHECK(removed.body.empty());
  send(signed_request(first, "DELETE", path, start + 7), store, 404);
  send(signed_request(second, "GET", "/v1/vault", start + 7), store, 401);

  const auto expiring_response = send(signed_request(first, "POST", "/v1/pairing", start + 8), store, 201);
  const auto expiring = json::parse(expiring_response.body);
  const auto expires = expiring.at("expires").get<std::int64_t>();
  CHECK(expires == start + 8 + sync::pairing_ttl_seconds);
  registration["code"] = expiring.at("code");
  const auto third = make_client();
  registration["device_key"] = crypto::to_base64(third.keys.public_key);
  const auto expired = send(signed_request(third, "POST", "/v1/devices", expires + 1, registration.dump()), store, 401);
  CHECK(json::parse(expired.body).at("error") == "pairing");
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("sync server distinguishes unknown routes from unsupported methods")
{
  sync::MemoryStore store;
  send({"GET", "/not-found", {}, {}, start}, store, 404);
  send({"DELETE", "/v1/vault", {}, {}, start}, store, 405);
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("sync server deletion revokes all devices and prevents writes and pairing")
{
  sync::MemoryStore store;
  const auto first = create_account(store);
  auto second = make_client();
  send(signed_request(first, "PUT", "/v1/vault", start, R"({"base":0,"blob":"AA=="})"), store, 200);
  const auto pairing = send(signed_request(first, "POST", "/v1/pairing", start + 1), store, 201);
  json registration{{"code", json::parse(pairing.body).at("code")},
                    {"device_key", crypto::to_base64(second.keys.public_key)}};
  const auto joined = send(signed_request(second, "POST", "/v1/devices", start + 2, registration.dump()), store, 201);
  const auto ids = json::parse(joined.body);
  second.account = ids.at("account").get<std::string>();
  second.device = ids.at("device").get<std::string>();

  const auto open = send(signed_request(first, "POST", "/v1/pairing", start + 3), store, 201);
  registration["code"] = json::parse(open.body).at("code");
  CHECK(send(signed_request(second, "DELETE", "/v1/accounts", start + 4), store, 204).body.empty());
  send(signed_request(first, "GET", "/v1/vault", start + 5), store, 401);
  send(signed_request(second, "DELETE", "/v1/accounts", start + 5), store, 401);
  send(signed_request(second, "POST", "/v1/devices", start + 6, registration.dump()), store, 401);
  send(signed_request(first, "PUT", "/v1/vault", start + 7, R"({"base":1,"blob":"AA=="})"), store, 401);
  CHECK_FALSE(store.store_vault(first.account, 0, "AA==").has_value());
  CHECK_FALSE(store.load_revision(first.account).has_value());
  CHECK_FALSE(store.load_vault(first.account).has_value());
}
