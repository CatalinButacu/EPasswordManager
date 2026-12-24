#include <barrier>
#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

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

  constexpr std::int64_t start = 1700000040;
  constexpr std::string_view invite = "AAAA-AAAA-AAAA-AAAA-AAAA-AAAA-AA";
  constexpr std::string_view normalized_invite = "AAAAAAAAAAAAAAAAAAAAAAAAAA";

  struct Client
  {
    crypto::SignKeys keys;
    std::string account;
    std::string device;
  };

  // -----------------------------------------------------------------------------------------------

  auto make_client() -> Client
  {
    auto keys = crypto::make_sign_keys();
    REQUIRE(keys.has_value());
    return {std::move(*keys), {}, {}};
  }

  // -----------------------------------------------------------------------------------------------

  auto signed_request(const Client& client, std::string method, std::string path, std::int64_t time,
                      std::string body = {}) -> sync::HttpRequest
  {
    const auto body_bytes = std::as_bytes(std::span(body));
    const auto signature =
        sync::sign_request(client.keys.secret.bytes(), method, path, time, body_bytes);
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

  // -----------------------------------------------------------------------------------------------

  auto send(const sync::HttpRequest& request, sync::Store& store, int status) -> sync::HttpResponse
  {
    auto response = sync::handle(request, store);
    INFO(response.body);
    const auto server_time = std::to_string(request.now);
    CHECK(response.headers.at("x-epm-server-time") == server_time);
    CHECK(response.headers.at("content-type") == "application/json");
    REQUIRE(response.status == status);
    return response;
  }

  // -----------------------------------------------------------------------------------------------

  auto response_field(const sync::HttpResponse& response, const char* name) -> json
  {
    const auto body = json::parse(response.body);
    return body.at(name);
  }

  // -----------------------------------------------------------------------------------------------

  auto response_text(const sync::HttpResponse& response, const char* name) -> std::string
  {
    const auto body = json::parse(response.body);
    const auto& field = body.at(name);
    return field.get<std::string>();
  }

  // -----------------------------------------------------------------------------------------------

  auto set_client_ids(Client& client, const sync::HttpResponse& response) -> void
  {
    const auto ids = json::parse(response.body);
    const auto& account = ids.at("account");
    client.account = account.get<std::string>();
    const auto& device = ids.at("device");
    client.device = device.get<std::string>();
  }

  // -----------------------------------------------------------------------------------------------

  auto corrupt_signature(sync::HttpRequest& request) -> void
  {
    auto& signature = request.headers.at("x-epm-signature");
    signature.clear();
  }

  // -----------------------------------------------------------------------------------------------

  auto seed_invite(sync::MemoryStore& store) -> void
  {
    store.add_invite(crypto::to_hex(crypto::sha256(std::as_bytes(std::span(normalized_invite)))));
  }

  // -----------------------------------------------------------------------------------------------

  auto account_request(const Client& client, std::int64_t time, std::string_view code = invite)
      -> sync::HttpRequest
  {
    json body{{"device_key", crypto::to_base64(client.keys.public_key)}};
    if (!code.empty())
    {
      body["invite"] = code;
    }
    return signed_request(client, "POST", "/v1/accounts", time, body.dump());
  }

  // -----------------------------------------------------------------------------------------------

  auto create_account(sync::MemoryStore& store, std::int64_t time = start - 1) -> Client
  {
    seed_invite(store);
    auto client = make_client();
    const auto response = send(account_request(client, time), store, 201);
    set_client_ids(client, response);
    return client;
  }

  // -----------------------------------------------------------------------------------------------

  auto base32_digit(char ch) -> std::uint32_t
  {
    constexpr std::string_view alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";
    const auto digit = alphabet.find(ch);
    REQUIRE(digit != std::string_view::npos);
    return static_cast<std::uint32_t>(digit);
  }

  // -----------------------------------------------------------------------------------------------

  auto decode_secret(const sync::HttpResponse& response) -> sync::TotpSecret
  {
    const auto encoded = response_text(response, "secret");
    sync::TotpSecret secret{};
    REQUIRE(encoded.size() == 32);

    std::uint32_t buffer = 0;
    std::size_t index = 0;
    int bits = 0;

    for (const auto ch : encoded)
    {
      buffer = (buffer << 5) | base32_digit(ch);
      bits += 5;

      if (bits >= 8)
      {
        bits -= 8;
        secret.at(index++) = static_cast<std::byte>((buffer >> bits) & 255u);
      }
    }
    return secret;
  }

  // -----------------------------------------------------------------------------------------------

  auto code_at(const sync::TotpSecret& secret, std::int64_t time) -> std::string
  {
    return sync::totp_code(secret, static_cast<std::uint64_t>(time / sync::totp_step_seconds));
  }

  // -----------------------------------------------------------------------------------------------

  auto setup_mfa(const Client& client, sync::Store& store, std::int64_t time = start - 60)
      -> sync::TotpSecret
  {
    const auto begin = send(signed_request(client, "POST", "/v1/mfa", time), store, 201);
    const auto secret = decode_secret(begin);
    const auto body = json{{"code", code_at(secret, time + 1)}}.dump();
    send(signed_request(client, "POST", "/v1/mfa/confirm", time + 1, body), store, 200);
    return secret;
  }

  // -----------------------------------------------------------------------------------------------

  auto pairing_code(const Client& client, sync::Store& store, std::int64_t time) -> std::string
  {
    const auto response = send(signed_request(client, "POST", "/v1/pairing", time), store, 201);
    return response_text(response, "code");
  }

  // -----------------------------------------------------------------------------------------------

  auto registration(const Client& client, std::string_view code) -> json
  {
    return {{"code", code}, {"device_key", crypto::to_base64(client.keys.public_key)}};
  }

  // -----------------------------------------------------------------------------------------------

  auto register_device(const Client& client, sync::Store& store, std::int64_t time,
                       const json& body, int status) -> sync::HttpResponse
  {
    return send(signed_request(client, "POST", "/v1/devices", time, body.dump()), store, status);
  }

  // -----------------------------------------------------------------------------------------------

  auto alternate_code_spelling(std::string code) -> std::string
  {
    for (auto& ch : code)
    {
      if (ch == '-')
      {
        ch = ' ';
      }
      else if (ch >= 'A' && ch <= 'Z')
      {
        ch = static_cast<char>(ch - 'A' + 'a');
      }
    }
    return code;
  }

  // -----------------------------------------------------------------------------------------------

  auto reject_codes(const sync::TotpSecret& secret, std::int64_t time) -> std::string
  {
    const auto previous = code_at(secret, time - 30);
    const auto current = code_at(secret, time);
    const auto next = code_at(secret, time + 30);
    auto code = current;

    for (char digit = '0'; digit <= '9'; ++digit)
    {
      code.front() = digit;
      if (code != previous && code != current && code != next)
      {
        return code;
      }
    }
    throw std::logic_error("Could not generate a wrong TOTP");
  }

  // -----------------------------------------------------------------------------------------------

  auto check_listed_device(const json& device, const Client& first, const Client& second,
                           std::int64_t first_added) -> void
  {
    const auto is_first = device.at("device") == first.device;
    CHECK(device.at("device") == (is_first ? first.device : second.device));
    CHECK(device.at("added") == (is_first ? first_added : start + 2));
  }

  // -----------------------------------------------------------------------------------------------

  auto check_device_listing(const sync::HttpResponse& response, const Client& first,
                            const Client& second, std::int64_t first_added) -> void
  {
    const auto devices = json::parse(response.body);
    REQUIRE(devices.size() == 2);
    for (const auto& device : devices)
    {
      check_listed_device(device, first, second, first_added);
    }
  }

  // -----------------------------------------------------------------------------------------------

  auto check_pairing_expiry(const Client& first, sync::Store& store, json& registration) -> void
  {
    const auto response = send(signed_request(first, "POST", "/v1/pairing", start + 8), store, 201);
    const auto expiring = json::parse(response.body);
    const auto& expiry_field = expiring.at("expires");
    const auto expires = expiry_field.get<std::int64_t>();
    CHECK(expires == start + 8 + sync::pairing_ttl_seconds);

    registration["code"] = expiring.at("code");
    const auto third = make_client();
    registration["device_key"] = crypto::to_base64(third.keys.public_key);
    const auto expired = register_device(third, store, expires + 1, registration, 401);
    CHECK(response_field(expired, "error") == "pairing");
  }
}

// -------------------------------------------------------------------------------------------------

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

// -------------------------------------------------------------------------------------------------

TEST_CASE("sync server does not consume an invite with a bad signature")
{
  sync::MemoryStore store;
  seed_invite(store);
  const auto client = make_client();
  auto request = account_request(client, start);
  corrupt_signature(request);
  const auto rejected = send(request, store, 401);
  CHECK(response_field(rejected, "error") == "signature");

  send(account_request(client, start), store, 201);
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("sync server checks the signed since path and returns only a changed vault")
{
  sync::MemoryStore store;
  const auto client = create_account(store, start - 61);
  setup_mfa(client, store);
  const auto empty = send(signed_request(client, "GET", "/v1/vault/since/0", start), store, 204);
  CHECK(empty.body.empty());

  send(signed_request(client, "GET", "/v1/vault/since/1", start + 1), store, 404);
  send(signed_request(client, "PUT", "/v1/vault", start + 2, R"({"base":0,"blob":"AP8="})"),
       store, 200);
  const auto changed =
      send(signed_request(client, "GET", "/v1/vault/since/0", start + 3), store, 200);
  const auto vault = json::parse(changed.body);
  CHECK(vault.at("revision") == 1);
  CHECK(vault.at("blob") == "AP8=");

  auto unchanged = signed_request(client, "GET", "/v1/vault/since/1", start + 4);
  unchanged.path.back() = '0';
  send(unchanged, store, 401);
  unchanged.path.back() = '1';
  const auto still_unchanged = send(unchanged, store, 204);
  CHECK(still_unchanged.body.empty());
  send(signed_request(client, "GET", "/v1/vault/since/18446744073709551616", start + 5),
       store, 400);
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("sync server stores the exact blob and enforces vault revisions")
{
  sync::MemoryStore store;
  const auto client = create_account(store, start - 61);
  setup_mfa(client, store);
  send(signed_request(client, "GET", "/v1/vault", start), store, 404);

  const json wrong_base{{"base", 1}, {"blob", "AP8="}};
  const auto empty_conflict =
      send(signed_request(client, "PUT", "/v1/vault", start + 1, wrong_base.dump()), store, 409);
  CHECK(response_field(empty_conflict, "revision") == 0);

  const json upload{{"base", 0}, {"blob", "AP8="}};
  const auto put =
      send(signed_request(client, "PUT", "/v1/vault", start + 2, upload.dump()), store, 200);
  CHECK(response_field(put, "revision") == 1);

  const auto get = send(signed_request(client, "GET", "/v1/vault", start + 3), store, 200);
  const auto vault = json::parse(get.body);
  CHECK(vault.at("revision") == 1);
  CHECK(vault.at("blob") == "AP8=");

  const auto conflict =
      send(signed_request(client, "PUT", "/v1/vault", start + 4, upload.dump()), store, 409);
  CHECK(response_field(conflict, "revision") == 1);
}

// -------------------------------------------------------------------------------------------------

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
  CHECK(response_field(clock, "error") == "clock");

  const auto valid = signed_request(client, "GET", "/v1/vault", start);
  send(valid, store, 404);
  const auto replay = send(valid, store, 401);
  CHECK(response_field(replay, "error") == "replay");
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("sync server rejects invalid vault uploads")
{
  sync::MemoryStore store;
  const auto client = create_account(store, start - 61);
  setup_mfa(client, store);

  const std::vector<std::byte> bytes(sync::max_blob_bytes + 1);
  const json oversized{{"base", 0}, {"blob", crypto::to_base64(bytes)}};
  send(signed_request(client, "PUT", "/v1/vault", start, oversized.dump()), store, 413);

  send(signed_request(client, "PUT", "/v1/vault", start + 1, R"({"base":0,"blob":"!"})"),
       store, 400);
  send(signed_request(client, "PUT", "/v1/vault", start + 2, "{"), store, 400);
  send(signed_request(client, "PUT", "/v1/vault", start + 3, R"({"base":0})"), store, 400);
  send(signed_request(client, "PUT", "/v1/vault", start + 4, R"({"base":-1,"blob":"AA=="})"),
       store, 400);
}

// -------------------------------------------------------------------------------------------------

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

// -------------------------------------------------------------------------------------------------

TEST_CASE("sync server pairs devices once, expires codes, and revokes devices")
{
  sync::MemoryStore store;
  constexpr auto first_added = start - 61;
  const auto first = create_account(store, first_added);
  const auto secret = setup_mfa(first, store);
  auto second = make_client();
  send(signed_request(first, "PUT", "/v1/vault", start, R"({"base":0,"blob":"AA=="})"), store, 200);

  const auto pairing = send(signed_request(first, "POST", "/v1/pairing", start + 1), store, 201);
  const auto code = alternate_code_spelling(response_text(pairing, "code"));
  auto body = registration(second, code);
  body["totp"] = code_at(secret, start + 2);
  const auto joined = register_device(second, store, start + 2, body, 201);
  const auto reuse = register_device(second, store, start + 3, body, 401);
  CHECK(response_field(reuse, "error") == "pairing");

  set_client_ids(second, joined);
  CHECK(second.account == first.account);
  const auto vault = send(signed_request(second, "GET", "/v1/vault", start + 4), store, 200);
  CHECK(response_field(vault, "blob") == "AA==");

  const auto listed = send(signed_request(first, "GET", "/v1/devices", start + 5), store, 200);
  check_device_listing(listed, first, second, first_added);

  const auto path = "/v1/devices/" + second.device;
  const auto removed = send(signed_request(first, "DELETE", path, start + 6), store, 204);
  CHECK(removed.body.empty());
  send(signed_request(first, "DELETE", path, start + 7), store, 404);
  send(signed_request(second, "GET", "/v1/vault", start + 7), store, 401);

  check_pairing_expiry(first, store, body);
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("sync server distinguishes unknown routes from unsupported methods")
{
  sync::MemoryStore store;
  send({"GET", "/not-found", {}, {}, start}, store, 404);
  send({"DELETE", "/v1/vault", {}, {}, start}, store, 405);
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("sync server deletion revokes all devices and prevents writes and pairing")
{
  sync::MemoryStore store;
  const auto first = create_account(store, start - 61);
  const auto secret = setup_mfa(first, store);
  auto second = make_client();
  send(signed_request(first, "PUT", "/v1/vault", start, R"({"base":0,"blob":"AA=="})"), store, 200);

  const auto pairing = send(signed_request(first, "POST", "/v1/pairing", start + 1), store, 201);
  json body{{"code", response_field(pairing, "code")},
            {"device_key", crypto::to_base64(second.keys.public_key)},
            {"totp", code_at(secret, start + 2)}};
  const auto joined = register_device(second, store, start + 2, body, 201);
  set_client_ids(second, joined);

  const auto open = send(signed_request(first, "POST", "/v1/pairing", start + 3), store, 201);
  body["code"] = response_field(open, "code");
  const auto removed =
      send(signed_request(second, "DELETE", "/v1/accounts", start + 4), store, 204);
  CHECK(removed.body.empty());

  send(signed_request(first, "GET", "/v1/vault", start + 5), store, 401);
  send(signed_request(second, "DELETE", "/v1/accounts", start + 5), store, 401);
  register_device(second, store, start + 6, body, 401);
  send(signed_request(first, "PUT", "/v1/vault", start + 7, R"({"base":1,"blob":"AA=="})"),
       store, 401);

  const auto stored = store.store_vault(first.account, 0, "AA==");
  CHECK_FALSE(stored.has_value());
  const auto revision = store.load_revision(first.account);
  CHECK_FALSE(revision.has_value());
  const auto vault = store.load_vault(first.account);
  CHECK_FALSE(vault.has_value());
  const auto mfa = store.load_mfa(first.account);
  CHECK_FALSE(mfa.has_value());
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("sync server requires MFA confirmation before writes and pairing")
{
  sync::MemoryStore store;
  const auto first = create_account(store);
  const auto upload = R"({"base":0,"blob":"AA=="})";
  const auto denied = send(signed_request(first, "PUT", "/v1/vault", start, upload), store, 403);
  CHECK(response_field(denied, "error") == "mfa");
  send(signed_request(first, "POST", "/v1/pairing", start + 1), store, 403);

  const auto begin = send(signed_request(first, "POST", "/v1/mfa", start + 2), store, 201);
  const auto secret = decode_secret(begin);
  send(signed_request(first, "PUT", "/v1/vault", start + 3, upload), store, 403);
  send(signed_request(first, "POST", "/v1/pairing", start + 4), store, 403);
  const auto wrong = json{{"code", reject_codes(secret, start + 5)}}.dump();
  send(signed_request(first, "POST", "/v1/mfa/confirm", start + 5, wrong), store, 403);

  const auto good = json{{"code", code_at(secret, start + 6)}}.dump();
  const auto confirm =
      send(signed_request(first, "POST", "/v1/mfa/confirm", start + 6, good), store, 200);
  const auto recovery = response_text(confirm, "recovery");
  const auto normalized = sync::normalize_pairing_code(recovery);
  REQUIRE(normalized.has_value());

  const auto mfa = store.load_mfa(first.account);
  REQUIRE(mfa.has_value());
  const auto recovery_hash = crypto::to_hex(crypto::sha256(std::as_bytes(std::span(*normalized))));
  CHECK(mfa->recovery_hash == recovery_hash);

  send(signed_request(first, "POST", "/v1/mfa/confirm", start + 7, good), store, 403);
  send(signed_request(first, "PUT", "/v1/vault", start + 8, upload), store, 200);
  send(signed_request(first, "POST", "/v1/pairing", start + 9), store, 201);
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("sync server accepts adjacent TOTP steps but never an older or reused step")
{
  sync::MemoryStore store;
  const auto first = create_account(store);
  const auto second = make_client();
  const sync::TotpSecret secret{};
  const sync::MfaRecord mfa{.version = "seed", .active = secret, .last_step = start / 30 - 3};
  REQUIRE(store.save_mfa(first.account, std::nullopt, mfa));

  const auto code = pairing_code(first, store, start);
  auto body = registration(second, code);
  body["totp"] = code_at(secret, start - 60);
  register_device(second, store, start + 1, body, 401);
  body["totp"] = code_at(secret, start - 30);
  register_device(second, store, start + 2, body, 201);

  body["code"] = pairing_code(first, store, start + 3);
  register_device(second, store, start + 4, body, 401);
  body["totp"] = code_at(secret, start + 30);
  register_device(second, store, start + 5, body, 201);
  body["code"] = pairing_code(first, store, start + 6);
  body["totp"] = code_at(secret, start);
  register_device(second, store, start + 7, body, 401);
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("sync server deletes a pairing code after five wrong second factors")
{
  sync::MemoryStore store;
  const auto first = create_account(store, start - 61);
  const auto second = make_client();
  const auto secret = setup_mfa(first, store);

  auto body = registration(second, pairing_code(first, store, start));
  body["totp"] = code_at(secret, start);
  body["recovery"] = "also supplied";
  auto unsigned_attempt = signed_request(second, "POST", "/v1/devices", start + 1, body.dump());
  corrupt_signature(unsigned_attempt);
  send(unsigned_attempt, store, 401);
  register_device(second, store, start + 1, body, 401);

  body.erase("recovery");
  body["totp"] = reject_codes(secret, start);
  for (std::int64_t offset = 2; offset <= 5; ++offset)
  {
    const auto failure = register_device(second, store, start + offset, body, 401);
    CHECK(response_field(failure, "error") == "mfa");
  }
  body["totp"] = code_at(secret, start);
  const auto gone = register_device(second, store, start + 6, body, 401);
  CHECK(response_field(gone, "error") == "pairing");
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("sync server recovery pairs once and requires MFA setup again")
{
  sync::MemoryStore store;
  const auto first = create_account(store);
  auto second = make_client();
  const auto pending = send(signed_request(first, "POST", "/v1/mfa", start), store, 201);
  const auto secret = decode_secret(pending);

  const auto code = json{{"code", code_at(secret, start + 1)}}.dump();
  const auto confirmed =
      send(signed_request(first, "POST", "/v1/mfa/confirm", start + 1, code), store, 200);
  const auto recovery = alternate_code_spelling(response_text(confirmed, "recovery"));
  auto body = registration(second, pairing_code(first, store, start + 2));
  const auto other_pairing = pairing_code(first, store, start + 3);
  body["recovery"] = recovery;

  const auto joined = register_device(second, store, start + 4, body, 201);
  second.account = first.account;
  second.device = response_text(joined, "device");
  const auto mfa = store.load_mfa(first.account);
  CHECK_FALSE(mfa.has_value());
  body["code"] = other_pairing;
  register_device(second, store, start + 5, body, 401);

  send(signed_request(second, "PUT", "/v1/vault", start + 6, R"({"base":0,"blob":"AA=="})"),
       store, 403);
  send(signed_request(second, "POST", "/v1/pairing", start + 7), store, 403);
  setup_mfa(second, store, start + 8);
  send(signed_request(second, "POST", "/v1/pairing", start + 10), store, 201);
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("sync server rotates MFA only with a current factor "
          "and keeps the old secret until confirmation")
{
  sync::MemoryStore store;
  const auto first = create_account(store, start - 61);
  const auto second = make_client();
  const auto old = setup_mfa(first, store);
  send(signed_request(first, "POST", "/v1/mfa", start), store, 403);
  const auto wrong = json{{"code", reject_codes(old, start)}}.dump();
  send(signed_request(first, "POST", "/v1/mfa", start + 1, wrong), store, 403);

  const auto current = json{{"code", code_at(old, start + 2)}}.dump();
  const auto pending =
      send(signed_request(first, "POST", "/v1/mfa", start + 2, current), store, 201);
  const auto next = decode_secret(pending);
  send(signed_request(first, "POST", "/v1/mfa", start + 3, current), store, 403);
  auto body = registration(second, pairing_code(first, store, start + 4));
  body["totp"] = code_at(old, start + 60);
  register_device(second, store, start + 60, body, 201);

  const auto confirm = json{{"code", code_at(next, start + 120)}}.dump();
  send(signed_request(first, "POST", "/v1/mfa/confirm", start + 120, confirm), store, 200);
  const auto mfa = store.load_mfa(first.account);
  REQUIRE(mfa.has_value());
  CHECK(mfa->active == next);
  CHECK_FALSE(mfa->pending.has_value());
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("parallel pairing requests cannot redeem the same TOTP on different pairing codes")
{
  sync::MemoryStore store;
  const auto first = create_account(store, start - 61);
  const auto second = make_client();
  const auto third = make_client();
  const auto secret = setup_mfa(first, store);

  auto first_body = registration(second, pairing_code(first, store, start));
  auto second_body = registration(third, pairing_code(first, store, start + 1));
  first_body["totp"] = code_at(secret, start);
  second_body["totp"] = first_body.at("totp");
  const auto first_request =
      signed_request(second, "POST", "/v1/devices", start + 2, first_body.dump());
  const auto second_request =
      signed_request(third, "POST", "/v1/devices", start + 2, second_body.dump());

  std::barrier gate(2);
  int first_status = 0;
  std::jthread worker([&]() -> void
  {
    gate.arrive_and_wait();
    first_status = sync::handle(first_request, store).status;
  });

  gate.arrive_and_wait();
  const auto second_status = sync::handle(second_request, store).status;
  worker.join();
  CHECK(((first_status == 201 && second_status == 401) ||
         (first_status == 401 && second_status == 201)));
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("sync server consumes a recovery code used to start rotation "
          "without disabling the active secret")
{
  sync::MemoryStore store;
  const auto first = create_account(store);
  const auto second = make_client();
  const auto pending = send(signed_request(first, "POST", "/v1/mfa", start), store, 201);
  const auto secret = decode_secret(pending);

  const auto code = json{{"code", code_at(secret, start + 1)}}.dump();
  const auto confirmed =
      send(signed_request(first, "POST", "/v1/mfa/confirm", start + 1, code), store, 200);
  const auto recovery = json::parse(confirmed.body);
  send(signed_request(first, "POST", "/v1/mfa", start + 2, recovery.dump()), store, 201);
  send(signed_request(first, "POST", "/v1/mfa", start + 3, recovery.dump()), store, 403);

  auto body = registration(second, pairing_code(first, store, start + 4));
  body["recovery"] = recovery.at("recovery");
  register_device(second, store, start + 5, body, 401);
  body.erase("recovery");
  body["totp"] = code_at(secret, start + 60);
  register_device(second, store, start + 60, body, 201);
}
