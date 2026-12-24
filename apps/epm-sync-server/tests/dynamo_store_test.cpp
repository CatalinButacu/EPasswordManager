#include <cstdlib>
#include <random>
#include <span>
#include <stdexcept>
#include <utility>

#include "dynamo_store.hpp"
#include <aws/core/Aws.h>
#include <aws/dynamodb/model/CreateTableRequest.h>
#include <aws/dynamodb/model/DeleteItemRequest.h>
#include <aws/dynamodb/model/DeleteTableRequest.h>
#include <aws/dynamodb/model/PutItemRequest.h>
#include <catch2/catch_test_macros.hpp>

import epm.crypto;

// ---------------------------------------------------------------------------------------------------------------------

namespace
{
  namespace model = Aws::DynamoDB::Model;
  namespace sync = epm::sync;
  namespace crypto = epm::crypto;

  struct AwsSession
  {
    Aws::SDKOptions options;

    AwsSession()
    {
      Aws::InitAPI(options);
    }
    ~AwsSession()
    {
      Aws::ShutdownAPI(options);
    }
  };

  // -------------------------------------------------------------------------------------------------------------------

  struct TestTable
  {
    Aws::DynamoDB::DynamoDBClient client{epm::sync::DynamoStore::client_configuration()};
    std::string name =
        "epm-sync-test-" + std::to_string(std::random_device{}()) + "-" + std::to_string(std::random_device{}());

    TestTable()
    {
      model::CreateTableRequest request;
      request.WithTableName(name)
          .WithBillingMode(model::BillingMode::PAY_PER_REQUEST)
          .AddAttributeDefinitions(
              model::AttributeDefinition{}.WithAttributeName("pk").WithAttributeType(model::ScalarAttributeType::S))
          .AddAttributeDefinitions(
              model::AttributeDefinition{}.WithAttributeName("sk").WithAttributeType(model::ScalarAttributeType::S))
          .AddKeySchema(model::KeySchemaElement{}.WithAttributeName("pk").WithKeyType(model::KeyType::HASH))
          .AddKeySchema(model::KeySchemaElement{}.WithAttributeName("sk").WithKeyType(model::KeyType::RANGE));
      const auto outcome = client.CreateTable(request);
      INFO((outcome.IsSuccess() ? "" : outcome.GetError().GetMessage().c_str()));
      REQUIRE(outcome.IsSuccess());
    }

    // -----------------------------------------------------------------------------------------------------------------

    ~TestTable()
    {
      model::DeleteTableRequest request;
      request.SetTableName(name);
      const auto outcome = client.DeleteTable(request);
      INFO((outcome.IsSuccess() ? "" : outcome.GetError().GetMessage().c_str()));
      CHECK(outcome.IsSuccess());
    }

    // -----------------------------------------------------------------------------------------------------------------

    auto add_invite(std::string_view hash) const -> void
    {
      model::PutItemRequest request;
      request.WithTableName(name)
          .AddItem("pk", model::AttributeValue(Aws::String("invite#" + std::string(hash))))
          .AddItem("sk", model::AttributeValue("invite"));
      REQUIRE(client.PutItem(request).IsSuccess());
    }

    // -----------------------------------------------------------------------------------------------------------------

    auto remove_head(std::string_view account) const -> void
    {
      model::DeleteItemRequest request;
      request.WithTableName(name)
          .AddKey("pk", model::AttributeValue(Aws::String("acct#" + std::string(account))))
          .AddKey("sk", model::AttributeValue("head"));
      REQUIRE(client.DeleteItem(request).IsSuccess());
    }
  };

  // -------------------------------------------------------------------------------------------------------------------

  auto signed_request(const crypto::SignKeys& keys, const sync::DeviceRecord& device, std::string method,
                      std::string path, std::int64_t now, std::string body = {}) -> sync::HttpRequest
  {
    const auto signature = sync::sign_request(keys.secret.bytes(), method, path, now, std::as_bytes(std::span(body)));
    REQUIRE(signature.has_value());
    return {std::move(method),
            std::move(path),
            {{"x-epm-account", device.account}, {"x-epm-device", device.device},
             {"x-epm-time", std::to_string(now)}, {"x-epm-signature", *signature}},
            std::move(body),
            now};
  }
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("DynamoDB persists sync state", "[dynamo_store]")
{
  const auto* endpoint = std::getenv("EPM_DYNAMODB_ENDPOINT");
  if (endpoint == nullptr || *endpoint == '\0')
  {
    SUCCEED("DynamoDB integration test not run: EPM_DYNAMODB_ENDPOINT is not set");
    return;
  }

  const AwsSession aws;
  const TestTable table;
  epm::sync::DynamoStore store(table.name);

  const auto keys = crypto::make_sign_keys();
  REQUIRE(keys.has_value());
  sync::DeviceRecord device{
      .account = "account", .device = "device", .public_key = keys->public_key, .added = 10, .last_time = 11};
  constexpr std::string_view invite = "aabb";
  table.add_invite(invite);
  CHECK_FALSE(store.create_account("unknown", device));
  CHECK_FALSE(store.load_revision(device.account).has_value());
  CHECK_FALSE(store.store_vault(device.account, 0, "orphan").has_value());
  REQUIRE(store.create_account(invite, device));
  CHECK(store.load_revision(device.account) == 0);
  auto other = device;
  other.account = "other";
  CHECK_FALSE(store.create_account(invite, other));
  CHECK_FALSE(store.find_device(other.account, other.device).has_value());
  table.add_invite(invite);
  CHECK_THROWS_AS(store.create_account(invite, device), std::runtime_error);
  REQUIRE(store.create_account(invite, other));
  const auto found = store.find_device(device.account, device.device);
  REQUIRE(found.has_value());
  CHECK(found->public_key == device.public_key);
  CHECK(found->added == 10);
  CHECK(found->last_time == 11);

  device.last_time = 125;
  device.minute = 2;
  device.count = 1;
  REQUIRE(store.save_device(device, 11));
  CHECK_FALSE(store.save_device(device, 11));

  CHECK_FALSE(store.load_vault(device.account).has_value());
  CHECK_FALSE(store.store_vault(device.account, 0, "needs MFA").has_value());
  CHECK_FALSE(store.add_pairing("needs-mfa", device.account, 20));
  const sync::TotpSecret secret{};
  const sync::MfaRecord mfa{.version = "active", .active = secret, .recovery_hash = "hash", .last_step = 1};
  REQUIRE(store.save_mfa(device.account, std::nullopt, mfa));
  REQUIRE(store.store_vault(device.account, 0, "first") == 1);
  CHECK(store.load_revision(device.account) == 1);
  CHECK_FALSE(store.store_vault(device.account, 0, "duplicate").has_value());
  REQUIRE(store.store_vault(device.account, 1, "second") == 2);
  CHECK_FALSE(store.store_vault(device.account, 1, "stale").has_value());
  const auto vault = store.load_vault(device.account);
  REQUIRE(vault.has_value());
  CHECK(vault->revision == 2);
  CHECK(vault->blob == "second");
  CHECK_THROWS_AS(store.store_vault(device.account, 2, std::string(401 * 1024, 'x')), std::runtime_error);
  CHECK(store.load_revision(device.account) == 2);

  const auto devices = store.list_devices(device.account);
  REQUIRE(devices.size() == 1);
  CHECK(devices.front().account == device.account);
  CHECK(devices.front().device == device.device);
  CHECK(devices.front().last_time == 125);
  CHECK(devices.front().minute == 2);
  CHECK(devices.front().count == 1);
  const auto unchanged = sync::handle(signed_request(*keys, device, "GET", "/v1/vault/since/2", 126), store);
  CHECK(unchanged.status == 204);
  CHECK(unchanged.body.empty());
  const auto changed = sync::handle(signed_request(*keys, device, "GET", "/v1/vault/since/1", 127), store);
  CHECK(changed.status == 200);
  CHECK(changed.body == R"({"blob":"second","revision":2})");
  auto paired = device;
  paired.device = "paired";
  REQUIRE(store.add_device(paired));
  CHECK(store.remove_device(device.account, paired.device));
  CHECK_FALSE(store.remove_device(device.account, paired.device));
  REQUIRE(store.add_device(paired));

  REQUIRE(store.add_pairing("expired", device.account, 20));
  CHECK_FALSE(store.load_pairing("expired", 20).has_value());

  REQUIRE(store.add_pairing("open", device.account, 20));
  table.remove_head(device.account);
  auto newcomer = paired;
  newcomer.device = "new-device";
  CHECK_FALSE(store.add_device(newcomer));
  CHECK_FALSE(store.store_vault(device.account, 0, "late").has_value());
  CHECK_FALSE(store.store_vault(device.account, 2, "late").has_value());
  const auto late = signed_request(*keys, device, "PUT", "/v1/vault", 128, R"({"base":2,"blob":"AA=="})");
  CHECK(sync::handle(late, store).status == 404);
  const auto deletion = signed_request(*keys, device, "DELETE", "/v1/accounts", 129);
  CHECK(sync::handle(deletion, store).status == 204);
  CHECK_FALSE(store.load_revision(device.account).has_value());
  CHECK_FALSE(store.load_vault(device.account).has_value());
  CHECK_FALSE(store.load_mfa(device.account).has_value());
  CHECK(store.list_devices(device.account).empty());
  CHECK(sync::handle(deletion, store).status == 401);
  const auto open = store.load_pairing("open", 19);
  REQUIRE(open.has_value());
  CHECK_FALSE(store.finish_pairing("open", *open, mfa, {.step = 2}, newcomer, 19));
  CHECK_FALSE(store.add_device(newcomer));
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("DynamoDB atomically changes MFA, counts pairing failures and consumes second factors", "[dynamo_store]")
{
  const auto* endpoint = std::getenv("EPM_DYNAMODB_ENDPOINT");
  if (endpoint == nullptr || *endpoint == '\0')
  {
    SUCCEED("DynamoDB integration test not run: EPM_DYNAMODB_ENDPOINT is not set");
    return;
  }

  const AwsSession aws;
  const TestTable table;
  epm::sync::DynamoStore store(table.name);
  const sync::DeviceRecord owner{.account = "account", .device = "owner"};
  auto newcomer = owner;
  newcomer.device = "newcomer";
  table.add_invite("invite");
  REQUIRE(store.create_account("invite", owner));

  const sync::TotpSecret secret{};
  const sync::MfaRecord pending{.version = "pending", .pending = secret};
  REQUIRE(store.save_mfa(owner.account, std::nullopt, pending));
  const auto enrollment = store.load_mfa(owner.account);
  REQUIRE(enrollment.has_value());
  CHECK(enrollment->pending == secret);
  CHECK_FALSE(enrollment->active.has_value());
  CHECK_FALSE(store.add_pairing("unconfirmed", owner.account, 200));
  const sync::MfaRecord active{.version = "active", .active = secret, .recovery_hash = "hash", .last_step = 1};
  REQUIRE(store.save_mfa(owner.account, pending, active));
  CHECK_FALSE(store.save_mfa(owner.account, pending, active));
  const auto confirmed = store.load_mfa(owner.account);
  REQUIRE(confirmed.has_value());
  CHECK(confirmed->active == secret);
  CHECK_FALSE(confirmed->pending.has_value());
  CHECK(confirmed->recovery_hash == "hash");

  REQUIRE(store.add_pairing("attempts", owner.account, 200));
  REQUIRE(store.add_pairing("first", owner.account, 200));
  REQUIRE(store.add_pairing("second", owner.account, 200));
  for (std::uint32_t i = 0; i < sync::max_pairing_failures; ++i)
  {
    const auto pairing = store.load_pairing("attempts", 100);
    REQUIRE(pairing.has_value());
    CHECK(pairing->failures == i);
    REQUIRE(store.finish_pairing("attempts", *pairing, active, {}, newcomer, 100));
    CHECK_FALSE(store.finish_pairing("attempts", *pairing, active, {}, newcomer, 100));
  }
  CHECK_FALSE(store.load_pairing("attempts", 100).has_value());
  CHECK_FALSE(store.find_device(owner.account, newcomer.device).has_value());

  const auto first = store.load_pairing("first", 100);
  const auto second = store.load_pairing("second", 100);
  REQUIRE(first.has_value());
  REQUIRE(second.has_value());
  REQUIRE(store.finish_pairing("first", *first, active, {.step = 2}, newcomer, 100));
  CHECK_FALSE(store.load_pairing("first", 100).has_value());
  auto other = newcomer;
  other.device = "other";
  CHECK_FALSE(store.finish_pairing("second", *second, active, {.step = 2}, other, 100));
  const auto used = store.load_mfa(owner.account);
  REQUIRE(used.has_value());
  CHECK(used->last_step == 2);
  CHECK_FALSE(store.finish_pairing("second", *second, used, {.step = 2}, other, 100));
  CHECK_FALSE(store.find_device(owner.account, other.device).has_value());

  REQUIRE(store.add_pairing("spare", owner.account, 200));
  const auto spare = store.load_pairing("spare", 100);
  REQUIRE(spare.has_value());
  REQUIRE(store.finish_pairing("second", *second, used, {.recovery = true}, other, 100));
  CHECK(store.find_device(owner.account, other.device).has_value());
  CHECK_FALSE(store.load_mfa(owner.account).has_value());
  other.device = "another";
  CHECK_FALSE(store.finish_pairing("spare", *spare, used, {.recovery = true}, other, 100));
  CHECK_FALSE(store.add_pairing("after-recovery", owner.account, 200));
  CHECK_FALSE(store.store_vault(owner.account, 0, "after recovery").has_value());
}
