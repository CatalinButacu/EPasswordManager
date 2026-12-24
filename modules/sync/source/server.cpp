module;

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

#include <nlohmann/json.hpp>
#include <openssl/crypto.h>

module epm.sync;

import epm.crypto;

// ---------------------------------------------------------------------------------------------------------------------

namespace
{
  namespace sync = epm::sync;
  namespace crypto = epm::crypto;
  using nlohmann::json;
  using sync::DeviceRecord;
  using sync::HttpRequest;
  using sync::HttpResponse;
  using sync::MfaRecord;
  using sync::PairingUse;
  using sync::Store;

  constexpr std::string_view device_path = "/v1/devices/";
  constexpr std::string_view since_path = "/v1/vault/since/";
  constexpr int store_attempts = 16;

  // -------------------------------------------------------------------------------------------------------------------

  auto reply(const HttpRequest& request, int status, json body = nullptr) -> HttpResponse
  {
    return {status,
            {{"content-type", "application/json"}, {"x-epm-server-time", std::to_string(request.now)}},
            status == 204 ? std::string{} : body.dump()};
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto error(const HttpRequest& request, int status, std::string_view text) -> HttpResponse
  {
    return reply(request, status, {{"error", text}});
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto header(const HttpRequest& request, const char* name) -> std::string_view
  {
    const auto it = request.headers.find(name);
    return it == request.headers.end() ? std::string_view{} : std::string_view(it->second);
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto verify(const HttpRequest& request, std::span<const std::byte, 32> public_key)
      -> std::expected<std::int64_t, std::string_view>
  {
    const auto text = header(request, "x-epm-time");
    if (text.empty())
    {
      return std::unexpected("signature");
    }

    std::int64_t time = 0;
    const auto end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, time);
    if (result.ec != std::errc{} || result.ptr != end)
    {
      return std::unexpected("signature");
    }

    const auto signature = header(request, "x-epm-signature");
    const auto body = std::as_bytes(std::span(request.body));
    if (!sync::verify_request(public_key, request.method, request.path, time, body, signature))
    {
      return std::unexpected("signature");
    }

    const auto high = std::max(time, request.now);
    const auto low = std::min(time, request.now);
    if (static_cast<std::uint64_t>(high) - static_cast<std::uint64_t>(low) > sync::max_clock_skew_seconds)
    {
      return std::unexpected("clock");
    }
    return time;
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto authenticate(const HttpRequest& request, Store& store) -> std::expected<DeviceRecord, HttpResponse>
  {
    const auto account = header(request, "x-epm-account");
    const auto device_id = header(request, "x-epm-device");
    if (account.empty() || device_id.empty())
    {
      return std::unexpected(error(request, 401, "device"));
    }
    for (int attempt = 0; attempt < store_attempts; ++attempt)
    {
      auto device = store.find_device(account, device_id);
      if (!device)
      {
        return std::unexpected(error(request, 401, "device"));
      }

      const auto time = verify(request, device->public_key);
      if (!time)
      {
        return std::unexpected(error(request, 401, time.error()));
      }
      const auto previous_time = device->last_time;
      if (*time <= previous_time)
      {
        return std::unexpected(error(request, 401, "replay"));
      }

      const auto minute = request.now / 60;
      if (minute != device->minute)
      {
        device->minute = minute;
        device->count = 0;
      }
      if (device->count >= sync::max_requests_per_minute)
      {
        return std::unexpected(error(request, 429, "rate"));
      }

      ++device->count;
      device->last_time = *time;
      if (store.save_device(*device, previous_time))
      {
        return std::move(*device);
      }
    }
    return std::unexpected(error(request, 503, "busy"));
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto verify_new_device(const HttpRequest& request, std::string_view encoded_key, int key_error_status)
      -> std::expected<DeviceRecord, HttpResponse>
  {
    DeviceRecord device;
    const auto key = crypto::from_base64(encoded_key);
    if (!key || key->size() != device.public_key.size())
    {
      return std::unexpected(error(request, key_error_status, "device_key"));
    }
    std::copy(key->begin(), key->end(), device.public_key.begin());

    const auto time = verify(request, device.public_key);
    if (!time)
    {
      return std::unexpected(error(request, 401, time.error()));
    }
    device.added = request.now;
    device.last_time = *time;
    return device;
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto assign_device_id(DeviceRecord& device) -> bool
  {
    auto id = sync::make_id();
    if (!id)
    {
      return false;
    }
    device.device = std::move(*id);
    return true;
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto code_hash(std::string_view code) -> std::string
  {
    const auto digest = crypto::sha256(std::as_bytes(std::span(code)));
    return crypto::to_hex(digest);
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto string_field(const json& body, const char* name) -> std::string_view
  {
    const auto it = body.find(name);
    return it != body.end() && it->is_string() ? it->get_ref<const std::string&>() : std::string_view{};
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto equal_codes(std::string_view left, std::string_view right) -> bool
  {
    return left.size() == right.size() && CRYPTO_memcmp(left.data(), right.data(), left.size()) == 0;
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto matching_step(const sync::TotpSecret& secret, std::string_view code, std::int64_t now,
                     std::int64_t last_step) -> std::optional<std::int64_t>
  {
    if (now < 0 || code.size() != 6 || code.find_first_not_of("0123456789") != std::string_view::npos)
    {
      return std::nullopt;
    }
    const auto current = now / sync::totp_step_seconds;
    for (auto step = current + 1; step >= current - 1 && step >= 0 && step > last_step; --step)
    {
      if (equal_codes(sync::totp_code(secret, static_cast<std::uint64_t>(step)), code))
      {
        return step;
      }
    }
    return std::nullopt;
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto match_factor(const MfaRecord& mfa, const json& body, const char* totp_field, std::int64_t now) -> PairingUse
  {
    if (!mfa.active)
    {
      return {};
    }
    const auto step = matching_step(*mfa.active, string_field(body, totp_field), now, mfa.last_step);
    if (step)
    {
      return {.step = step};
    }
    const auto recovery = sync::normalize_pairing_code(string_field(body, "recovery"));
    const bool matches = recovery && !mfa.recovery_hash.empty() && equal_codes(code_hash(*recovery), mfa.recovery_hash);
    return {.recovery = matches};
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto post_mfa(const HttpRequest& request, Store& store, std::string_view account) -> HttpResponse
  {
    const auto body = request.body.empty() ? json::object() : json::parse(request.body, nullptr, false);
    sync::TotpSecret secret{};
    const auto version = sync::make_id();
    if (!version || !crypto::fill_random(secret))
    {
      return error(request, 500, "mfa");
    }
    for (int attempt = 0; attempt < store_attempts; ++attempt)
    {
      const auto mfa = store.load_mfa(account);
      auto next = mfa.value_or(MfaRecord{});
      if (next.active)
      {
        const auto use = match_factor(next, body, "code", request.now);
        if (!use.step && !use.recovery)
        {
          return error(request, 403, "mfa");
        }
        if (use.step)
        {
          next.last_step = *use.step;
        }
        else
        {
          next.recovery_hash.clear();
        }
      }
      else if (!body.is_object())
      {
        return error(request, 400, "json");
      }
      next.pending = secret;
      next.version = *version;
      if (store.save_mfa(account, mfa, next))
      {
        auto response = reply(request, 201, {{"secret", sync::base32_encode(secret)}});
        response.headers.emplace("cache-control", "no-store");
        return response;
      }
      if (!store.load_revision(account))
      {
        return error(request, 404, "account");
      }
    }
    return error(request, 503, "busy");
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto confirm_mfa(const HttpRequest& request, Store& store, std::string_view account) -> HttpResponse
  {
    const auto body = json::parse(request.body, nullptr, false);
    const auto code = string_field(body, "code");
    for (int attempt = 0; attempt < store_attempts; ++attempt)
    {
      const auto mfa = store.load_mfa(account);
      if (!mfa || !mfa->pending)
      {
        return error(request, 403, "mfa");
      }
      const auto step = matching_step(*mfa->pending, code, request.now, mfa->last_step);
      if (!step)
      {
        return error(request, 403, "mfa");
      }
      const auto recovery = sync::make_pairing_code();
      const auto version = sync::make_id();
      if (!recovery || !version)
      {
        return error(request, 500, "mfa");
      }
      const auto normalized = sync::normalize_pairing_code(*recovery);
      if (!normalized)
      {
        return error(request, 500, "mfa");
      }
      const MfaRecord next{.version = *version,
                           .pending = std::nullopt,
                           .active = mfa->pending,
                           .recovery_hash = code_hash(*normalized),
                           .last_step = *step};
      if (store.save_mfa(account, mfa, next))
      {
        auto response = reply(request, 200, {{"recovery", *recovery}});
        response.headers.emplace("cache-control", "no-store");
        return response;
      }
      if (!store.load_revision(account))
      {
        return error(request, 404, "account");
      }
    }
    return error(request, 503, "busy");
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto post_accounts(const HttpRequest& request, Store& store) -> HttpResponse
  {
    const auto body = json::parse(request.body);
    auto device = verify_new_device(request, body.at("device_key").get_ref<const std::string&>(), 400);
    if (!device)
    {
      return std::move(device.error());
    }
    const auto invite = sync::normalize_pairing_code(body.at("invite").get_ref<const std::string&>());
    if (!invite)
    {
      return error(request, 403, "invite");
    }
    if (!assign_device_id(*device))
    {
      return error(request, 500, "device");
    }
    auto account = sync::make_id();
    if (!account)
    {
      return error(request, 500, "account");
    }
    device->account = std::move(*account);
    if (!store.create_account(code_hash(*invite), *device))
    {
      return error(request, 403, "invite");
    }
    return reply(request, 201, {{"account", device->account}, {"device", device->device}});
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto get_vault(const HttpRequest& request, Store& store, std::string_view account) -> HttpResponse
  {
    const auto vault = store.load_vault(account);
    if (!vault)
    {
      return error(request, 404, "vault");
    }
    return reply(request, 200, {{"revision", vault->revision}, {"blob", vault->blob}});
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto get_vault_since(const HttpRequest& request, Store& store, std::string_view account, std::string_view since)
      -> HttpResponse
  {
    std::uint64_t known = 0;
    const auto end = since.data() + since.size();
    const auto result = std::from_chars(since.data(), end, known);
    if (result.ec != std::errc{} || result.ptr != end)
    {
      return error(request, 400, "revision");
    }
    const auto revision = store.load_revision(account);
    if (!revision)
    {
      return error(request, 404, "account");
    }
    return *revision == known ? reply(request, 204) : get_vault(request, store, account);
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto put_vault(const HttpRequest& request, Store& store, std::string_view account) -> HttpResponse
  {
    const auto mfa = store.load_mfa(account);
    if (!mfa || !mfa->active)
    {
      return error(request, 403, "mfa");
    }
    auto body = json::parse(request.body);
    const auto& base = body.at("base");
    if (!base.is_number_unsigned())
    {
      return error(request, 400, "base");
    }
    auto& blob = body.at("blob").get_ref<std::string&>();
    const auto decoded = crypto::from_base64(blob);
    if (!decoded)
    {
      return error(request, 400, "blob");
    }
    if (decoded->size() > sync::max_blob_bytes)
    {
      return error(request, 413, "blob");
    }

    const auto revision = store.store_vault(account, base.get<std::uint64_t>(), std::move(blob));
    if (!revision)
    {
      const auto current = store.load_revision(account);
      if (!current)
      {
        return error(request, 404, "account");
      }
      const auto latest_mfa = store.load_mfa(account);
      if (!latest_mfa || !latest_mfa->active)
      {
        return error(request, 403, "mfa");
      }
      return reply(request, 409, {{"revision", *current}});
    }
    return reply(request, 200, {{"revision", *revision}});
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto post_pairing(const HttpRequest& request, Store& store, std::string_view account) -> HttpResponse
  {
    const auto code = sync::make_pairing_code();
    if (!code)
    {
      return error(request, 500, "pairing");
    }
    const auto normalized = sync::normalize_pairing_code(*code);
    if (!normalized || request.now > std::numeric_limits<std::int64_t>::max() - sync::pairing_ttl_seconds)
    {
      return error(request, 500, "pairing");
    }
    const auto expires = request.now + sync::pairing_ttl_seconds;
    if (!store.add_pairing(code_hash(*normalized), account, expires))
    {
      return error(request, 403, "mfa");
    }
    return reply(request, 201, {{"code", *code}, {"expires", expires}});
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto post_devices(const HttpRequest& request, Store& store) -> HttpResponse
  {
    const auto body = json::parse(request.body, nullptr, false);
    auto device = verify_new_device(request, string_field(body, "device_key"), 401);
    if (!device)
    {
      return std::move(device.error());
    }
    const auto code = sync::normalize_pairing_code(string_field(body, "code"));
    if (!code)
    {
      return error(request, 401, "pairing");
    }
    const auto hash = code_hash(*code);
    if (!assign_device_id(*device))
    {
      return error(request, 500, "device");
    }
    for (int attempt = 0; attempt < store_attempts; ++attempt)
    {
      const auto pairing = store.load_pairing(hash, request.now);
      if (!pairing || !store.load_revision(pairing->account))
      {
        return error(request, 401, "pairing");
      }
      device->account = pairing->account;
      const auto mfa = store.load_mfa(device->account);
      const bool one_factor = body.contains("totp") != body.contains("recovery");
      const auto use = mfa && one_factor ? match_factor(*mfa, body, "totp", request.now) : PairingUse{};
      if (store.finish_pairing(hash, *pairing, mfa, use, *device, request.now))
      {
        if (!use.step && !use.recovery)
        {
          return error(request, 401, "mfa");
        }
        return reply(request, 201, {{"account", device->account}, {"device", device->device}});
      }
    }
    return error(request, 503, "busy");
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto get_devices(const HttpRequest& request, Store& store, std::string_view account) -> HttpResponse
  {
    auto body = json::array();
    for (const auto& device : store.list_devices(account))
    {
      body.push_back({{"device", device.device}, {"added", device.added}});
    }
    return reply(request, 200, std::move(body));
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto delete_device(const HttpRequest& request, Store& store, std::string_view account, std::string_view id)
      -> HttpResponse
  {
    if (!store.remove_device(account, id))
    {
      return error(request, 404, "device");
    }
    return reply(request, 204);
  }
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::sync::handle(const HttpRequest& request, Store& store) -> HttpResponse
{
  try
  {
    const std::string_view path = request.path;
    const auto& method = request.method;
    if (path == "/v1/accounts" && method == "POST")
    {
      return post_accounts(request, store);
    }
    if (path == "/v1/devices" && method == "POST")
    {
      return post_devices(request, store);
    }

    const auto id = path.starts_with(device_path) ? path.substr(device_path.size()) : std::string_view{};
    const bool device_path_matched = !id.empty() && id.find('/') == std::string_view::npos;
    const bool since = path.starts_with(since_path);
    const bool vault = path == "/v1/vault";
    const bool pairing = path == "/v1/pairing";
    const bool devices = path == "/v1/devices";
    const bool accounts = path == "/v1/accounts";
    const bool mfa = path == "/v1/mfa";
    const bool confirm = path == "/v1/mfa/confirm";
    if (!vault && !since && !pairing && !devices && !device_path_matched && !accounts && !mfa && !confirm)
    {
      return error(request, 404, "path");
    }
    if (!((vault && (method == "GET" || method == "PUT")) || (since && method == "GET") ||
          ((pairing || mfa || confirm) && method == "POST") || (devices && method == "GET") ||
          ((accounts || device_path_matched) && method == "DELETE")))
    {
      return error(request, 405, "method");
    }

    auto device = authenticate(request, store);
    if (!device)
    {
      return std::move(device.error());
    }
    const auto& account = device->account;
    if (accounts)
    {
      store.delete_account(account, device->device);
      return reply(request, 204);
    }
    if (since)
    {
      return get_vault_since(request, store, account, path.substr(since_path.size()));
    }
    if (!store.load_revision(account))
    {
      return error(request, 404, "account");
    }
    if (vault)
    {
      return method == "PUT" ? put_vault(request, store, account) : get_vault(request, store, account);
    }
    if (mfa)
    {
      return post_mfa(request, store, account);
    }
    if (confirm)
    {
      return confirm_mfa(request, store, account);
    }
    if (pairing)
    {
      return post_pairing(request, store, account);
    }
    if (devices)
    {
      return get_devices(request, store, account);
    }
    return delete_device(request, store, account, id);
  }
  catch (const json::exception&)
  {
    return error(request, 400, "json");
  }
}
