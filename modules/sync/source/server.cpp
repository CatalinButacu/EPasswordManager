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
  using sync::Store;

  constexpr std::string_view device_path = "/v1/devices/";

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

    // Unsigned subtraction keeps the distance representable even across the signed range.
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
    if (*time <= device->last_time)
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
    store.save_device(*device);
    return std::move(*device);
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto verify_new_device(const HttpRequest& request, const json& body) -> std::expected<DeviceRecord, HttpResponse>
  {
    DeviceRecord device;
    const auto key = crypto::from_base64(body.at("device_key").get_ref<const std::string&>());
    if (!key || key->size() != device.public_key.size())
    {
      return std::unexpected(error(request, 400, "device_key"));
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

  auto add_device(const HttpRequest& request, Store& store, const DeviceRecord& device) -> HttpResponse
  {
    if (!store.add_device(device))
    {
      return error(request, 500, "device");
    }
    return reply(request, 201, {{"account", device.account}, {"device", device.device}});
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto post_accounts(const HttpRequest& request, Store& store) -> HttpResponse
  {
    const auto body = json::parse(request.body);
    auto device = verify_new_device(request, body);
    if (!device)
    {
      return std::move(device.error());
    }
    if (!store.count_new_account(request.now / 86400, sync::max_new_accounts_per_day))
    {
      return error(request, 429, "accounts");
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
    return add_device(request, store, *device);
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

  auto put_vault(const HttpRequest& request, Store& store, std::string_view account) -> HttpResponse
  {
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
      const auto current = store.load_vault(account);
      return reply(request, 409, {{"revision", current ? current->revision : 0}});
    }
    return reply(request, 200, {{"revision", *revision}});
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto pairing_hash(std::string_view code) -> std::string
  {
    const auto digest = crypto::sha256(std::as_bytes(std::span(code)));
    return crypto::to_hex(digest);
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
    store.add_pairing(pairing_hash(*normalized), account, expires);
    return reply(request, 201, {{"code", *code}, {"expires", expires}});
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto post_devices(const HttpRequest& request, Store& store) -> HttpResponse
  {
    const auto body = json::parse(request.body);
    const auto code = sync::normalize_pairing_code(body.at("code").get_ref<const std::string&>());
    auto device = verify_new_device(request, body);
    if (!device)
    {
      return std::move(device.error());
    }
    if (!assign_device_id(*device))
    {
      return error(request, 500, "device");
    }
    if (!code)
    {
      return error(request, 401, "pairing");
    }
    auto account = store.take_pairing(pairing_hash(*code), request.now);
    if (!account)
    {
      return error(request, 401, "pairing");
    }
    device->account = std::move(*account);
    return add_device(request, store, *device);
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
    const bool vault = path == "/v1/vault";
    const bool pairing = path == "/v1/pairing";
    const bool devices = path == "/v1/devices";
    if (!vault && !pairing && !devices && !device_path_matched && path != "/v1/accounts")
    {
      return error(request, 404, "path");
    }
    if (!((vault && (method == "GET" || method == "PUT")) || (pairing && method == "POST") ||
          (devices && method == "GET") || (device_path_matched && method == "DELETE")))
    {
      return error(request, 405, "method");
    }

    auto device = authenticate(request, store);
    if (!device)
    {
      return std::move(device.error());
    }
    const auto& account = device->account;
    if (vault)
    {
      return method == "GET" ? get_vault(request, store, account) : put_vault(request, store, account);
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
