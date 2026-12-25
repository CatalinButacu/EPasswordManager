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

// -------------------------------------------------------------------------------------------------

namespace
{
  namespace model = Aws::DynamoDB::Model;
  namespace sync = epm::sync;
  namespace crypto = epm::crypto;
  using sync::DeviceRecord;
  using sync::DynamoStore;
  using sync::MfaRecord;
  using sync::PairingRecord;

  struct AwsSession
  {
    Aws::SDKOptions options;

    AwsSession()
    {
      Aws::InitAPI(options);
    }

    // ---------------------------------------------------------------------------------------------

    ~AwsSession()
    {
      Aws::ShutdownAPI(options);
    }

    AwsSession(const AwsSession&) = delete;
    AwsSession(AwsSession&&) = delete;
    auto operator=(const AwsSession&) -> AwsSession& = delete;
    auto operator=(AwsSession&&) -> AwsSession& = delete;
  };

  // -----------------------------------------------------------------------------------------------

  auto random_table_name() -> std::string
  {
    const auto first = std::random_device{}();
    const auto second = std::random_device{}();
    const auto prefix = std::to_string(first);
    return "epm-sync-test-" + prefix + "-" + std::to_string(second);
  }

  // -----------------------------------------------------------------------------------------------

  auto string_attribute(const char* name) -> model::AttributeDefinition
  {
    model::AttributeDefinition definition;
    definition.SetAttributeName(name);
    definition.SetAttributeType(model::ScalarAttributeType::S);
    return definition;
  }

  // -----------------------------------------------------------------------------------------------

  auto key_schema(const char* name, model::KeyType type) -> model::KeySchemaElement
  {
    model::KeySchemaElement key;
    key.SetAttributeName(name);
    key.SetKeyType(type);
    return key;
  }

  // -----------------------------------------------------------------------------------------------

  template <class Outcome>
  auto outcome_message(const Outcome& outcome) -> std::string
  {
    if (outcome.IsSuccess())
    {
      return {};
    }

    const auto& error = outcome.GetError();
    const auto& message = error.GetMessage();
    return std::string(message.c_str());
  }

  // -----------------------------------------------------------------------------------------------

  struct TestTable
  {
    Aws::DynamoDB::DynamoDBClient client{DynamoStore::client_configuration()};
    std::string name = random_table_name();

    TestTable()
    {
      model::CreateTableRequest request;
      request.SetTableName(name);
      request.SetBillingMode(model::BillingMode::PAY_PER_REQUEST);
      request.AddAttributeDefinitions(string_attribute("pk"));
      request.AddAttributeDefinitions(string_attribute("sk"));
      request.AddKeySchema(key_schema("pk", model::KeyType::HASH));
      request.AddKeySchema(key_schema("sk", model::KeyType::RANGE));

      const auto outcome = client.CreateTable(request);
      INFO(outcome_message(outcome));
      REQUIRE(outcome.IsSuccess());
    }

    // ---------------------------------------------------------------------------------------------

    ~TestTable()
    {
      model::DeleteTableRequest request;
      request.SetTableName(name);
      const auto outcome = client.DeleteTable(request);
      INFO(outcome_message(outcome));
      CHECK(outcome.IsSuccess());
    }

    TestTable(const TestTable&) = delete;
    TestTable(TestTable&&) = delete;
    auto operator=(const TestTable&) -> TestTable& = delete;
    auto operator=(TestTable&&) -> TestTable& = delete;

    // ---------------------------------------------------------------------------------------------

    auto add_invite(std::string_view hash) const -> void
    {
      model::PutItemRequest request;
      request.SetTableName(name);
      request.AddItem("pk", model::AttributeValue(Aws::String("invite#" + std::string(hash))));
      request.AddItem("sk", model::AttributeValue("invite"));
      const auto outcome = client.PutItem(request);
      REQUIRE(outcome.IsSuccess());
    }

    // ---------------------------------------------------------------------------------------------

    auto remove_head(std::string_view account) const -> void
    {
      model::DeleteItemRequest request;
      request.SetTableName(name);
      request.AddKey("pk", model::AttributeValue(Aws::String("acct#" + std::string(account))));
      request.AddKey("sk", model::AttributeValue("head"));
      const auto outcome = client.DeleteItem(request);
      REQUIRE(outcome.IsSuccess());
    }
  };

  // -----------------------------------------------------------------------------------------------

  auto signed_request(const crypto::SignKeys& keys, const DeviceRecord& device, std::string method,
                      std::string path, std::int64_t now, std::string body = {})
      -> sync::HttpRequest
  {
    const auto signature = sync::sign_request(keys.secret.bytes(), method, path, now,
                                             std::as_bytes(std::span(body)));
    REQUIRE(signature.has_value());

    return {std::move(method),
            std::move(path),
            {{"x-epm-account", device.account}, {"x-epm-device", device.device},
             {"x-epm-time", std::to_string(now)}, {"x-epm-signature", *signature}},
            std::move(body),
            now};
  }

  // -----------------------------------------------------------------------------------------------

  auto has_dynamo_endpoint() -> bool
  {
    const auto* endpoint = std::getenv("EPM_DYNAMODB_ENDPOINT");
    return endpoint != nullptr && *endpoint != '\0';
  }

  // -----------------------------------------------------------------------------------------------

  auto check_account_creation(const TestTable& table, DynamoStore& store,
                              const DeviceRecord& device) -> void
  {
    constexpr std::string_view invite = "aabb";
    table.add_invite(invite);
    CHECK_FALSE(store.create_account("unknown", device));
    const auto missing_revision = store.load_revision(device.account);
    CHECK_FALSE(missing_revision.has_value());
    const auto orphan = store.store_vault(device.account, 0, "orphan");
    CHECK_FALSE(orphan.has_value());

    REQUIRE(store.create_account(invite, device));
    CHECK(store.load_revision(device.account) == 0);
    auto other = device;
    other.account = "other";
    CHECK_FALSE(store.create_account(invite, other));
    const auto missing_device = store.find_device(other.account, other.device);
    CHECK_FALSE(missing_device.has_value());

    table.add_invite(invite);
    CHECK_THROWS_AS(store.create_account(invite, device), std::runtime_error);
    REQUIRE(store.create_account(invite, other));
    const auto found = store.find_device(device.account, device.device);
    REQUIRE(found.has_value());
    CHECK(found->public_key == device.public_key);
    CHECK(found->added == 10);
    CHECK(found->last_time == 11);
  }

  // -----------------------------------------------------------------------------------------------

  auto check_device_save(DynamoStore& store, DeviceRecord& device) -> void
  {
    device.last_time = 125;
    device.minute = 2;
    device.count = 1;
    REQUIRE(store.save_device(device, 11));
    CHECK_FALSE(store.save_device(device, 11));
  }

  // -----------------------------------------------------------------------------------------------

  auto check_mfa_required(DynamoStore& store, std::string_view account) -> void
  {
    const auto missing_vault = store.load_vault(account);
    CHECK_FALSE(missing_vault.has_value());
    const auto blocked_save = store.store_vault(account, 0, "needs MFA");
    CHECK_FALSE(blocked_save.has_value());
    CHECK_FALSE(store.add_pairing("needs-mfa", account, 20));
  }

  // -----------------------------------------------------------------------------------------------

  auto check_vault_revisions(DynamoStore& store, std::string_view account) -> void
  {
    REQUIRE(store.store_vault(account, 0, "first") == 1);
    CHECK(store.load_revision(account) == 1);
    const auto duplicate = store.store_vault(account, 0, "duplicate");
    CHECK_FALSE(duplicate.has_value());
    REQUIRE(store.store_vault(account, 1, "second") == 2);
    const auto stale = store.store_vault(account, 1, "stale");
    CHECK_FALSE(stale.has_value());

    const auto vault = store.load_vault(account);
    REQUIRE(vault.has_value());
    CHECK(vault->revision == 2);
    CHECK(vault->blob == "second");
    CHECK_THROWS_AS(store.store_vault(account, 2, std::string(401 * 1024, 'x')),
                    std::runtime_error);
    CHECK(store.load_revision(account) == 2);
  }

  // -----------------------------------------------------------------------------------------------

  auto check_saved_device(DynamoStore& store, const DeviceRecord& device) -> void
  {
    const auto devices = store.list_devices(device.account);
    REQUIRE(devices.size() == 1);
    const auto& saved = devices.front();
    CHECK(saved.account == device.account);
    CHECK(saved.device == device.device);
    CHECK(saved.last_time == 125);
    CHECK(saved.minute == 2);
    CHECK(saved.count == 1);
  }

  // -----------------------------------------------------------------------------------------------

  auto check_vault_download(DynamoStore& store, const crypto::SignKeys& keys,
                            const DeviceRecord& device) -> void
  {
    const auto unchanged =
        sync::handle(signed_request(keys, device, "GET", "/v1/vault/since/2", 126), store);
    CHECK(unchanged.status == 204);
    CHECK(unchanged.body.empty());

    const auto changed =
        sync::handle(signed_request(keys, device, "GET", "/v1/vault/since/1", 127), store);
    CHECK(changed.status == 200);
    CHECK(changed.body == R"({"blob":"second","revision":2})");
  }

  // -----------------------------------------------------------------------------------------------

  auto check_device_removal(DynamoStore& store, const DeviceRecord& paired) -> void
  {
    REQUIRE(store.add_device(paired));
    CHECK(store.remove_device(paired.account, paired.device));
    CHECK_FALSE(store.remove_device(paired.account, paired.device));
    REQUIRE(store.add_device(paired));
  }

  // -----------------------------------------------------------------------------------------------

  auto check_missing_head(DynamoStore& store, const crypto::SignKeys& keys,
                          const DeviceRecord& device, const DeviceRecord& newcomer) -> void
  {
    CHECK_FALSE(store.add_device(newcomer));
    const auto initial_write = store.store_vault(device.account, 0, "late");
    CHECK_FALSE(initial_write.has_value());
    const auto next_write = store.store_vault(device.account, 2, "late");
    CHECK_FALSE(next_write.has_value());

    const auto late =
        signed_request(keys, device, "PUT", "/v1/vault", 128, R"({"base":2,"blob":"AA=="})");
    CHECK(sync::handle(late, store).status == 404);
  }

  // -----------------------------------------------------------------------------------------------

  auto check_account_deletion(DynamoStore& store, const crypto::SignKeys& keys,
                              const DeviceRecord& device, const DeviceRecord& newcomer,
                              const MfaRecord& mfa) -> void
  {
    const auto deletion = signed_request(keys, device, "DELETE", "/v1/accounts", 129);
    CHECK(sync::handle(deletion, store).status == 204);
    const auto missing_revision = store.load_revision(device.account);
    CHECK_FALSE(missing_revision.has_value());
    const auto missing_vault = store.load_vault(device.account);
    CHECK_FALSE(missing_vault.has_value());
    const auto missing_mfa = store.load_mfa(device.account);
    CHECK_FALSE(missing_mfa.has_value());

    const auto devices = store.list_devices(device.account);
    CHECK(devices.empty());
    CHECK(sync::handle(deletion, store).status == 401);
    const auto open = store.load_pairing("open", 19);
    REQUIRE(open.has_value());
    CHECK_FALSE(store.finish_pairing("open", *open, mfa, {.step = 2}, newcomer, 19));
    CHECK_FALSE(store.add_device(newcomer));
  }

  // -----------------------------------------------------------------------------------------------

  auto check_deleted_account(const TestTable& table, DynamoStore& store,
                             const crypto::SignKeys& keys, const DeviceRecord& device,
                             const DeviceRecord& paired, const MfaRecord& mfa) -> void
  {
    REQUIRE(store.add_pairing("open", device.account, 20));
    table.remove_head(device.account);
    auto newcomer = paired;
    newcomer.device = "new-device";
    check_missing_head(store, keys, device, newcomer);
    check_account_deletion(store, keys, device, newcomer, mfa);
  }

  // -----------------------------------------------------------------------------------------------

  auto check_mfa_enrollment(DynamoStore& store, std::string_view account, const MfaRecord& active,
                            const sync::TotpSecret& secret) -> void
  {
    const MfaRecord pending{.version = "pending", .pending = secret};
    REQUIRE(store.save_mfa(account, std::nullopt, pending));
    const auto enrollment = store.load_mfa(account);
    REQUIRE(enrollment.has_value());
    CHECK(enrollment->pending == secret);
    CHECK_FALSE(enrollment->active.has_value());
    CHECK_FALSE(store.add_pairing("unconfirmed", account, 200));

    REQUIRE(store.save_mfa(account, pending, active));
    CHECK_FALSE(store.save_mfa(account, pending, active));
    const auto confirmed = store.load_mfa(account);
    REQUIRE(confirmed.has_value());
    CHECK(confirmed->active == secret);
    CHECK_FALSE(confirmed->pending.has_value());
    CHECK(confirmed->recovery_hash == "hash");
  }

  // -----------------------------------------------------------------------------------------------

  auto check_pairing_attempts(DynamoStore& store, const MfaRecord& active,
                              const DeviceRecord& newcomer) -> void
  {
    REQUIRE(store.add_pairing("attempts", newcomer.account, 200));
    REQUIRE(store.add_pairing("first", newcomer.account, 200));
    REQUIRE(store.add_pairing("second", newcomer.account, 200));

    for (std::uint32_t i = 0; i < sync::max_pairing_failures; ++i)
    {
      const auto pairing = store.load_pairing("attempts", 100);
      REQUIRE(pairing.has_value());
      CHECK(pairing->failures == i);
      REQUIRE(store.finish_pairing("attempts", *pairing, active, {}, newcomer, 100));
      CHECK_FALSE(store.finish_pairing("attempts", *pairing, active, {}, newcomer, 100));
    }

    const auto exhausted = store.load_pairing("attempts", 100);
    CHECK_FALSE(exhausted.has_value());
    const auto missing_device = store.find_device(newcomer.account, newcomer.device);
    CHECK_FALSE(missing_device.has_value());
  }

  // -----------------------------------------------------------------------------------------------

  auto check_recovery(DynamoStore& store, const MfaRecord& used, const PairingRecord& second,
                      DeviceRecord& other) -> void
  {
    REQUIRE(store.add_pairing("spare", other.account, 200));
    const auto spare = store.load_pairing("spare", 100);
    REQUIRE(spare.has_value());
    REQUIRE(store.finish_pairing("second", second, used, {.recovery = true}, other, 100));
    const auto added_device = store.find_device(other.account, other.device);
    CHECK(added_device.has_value());
    const auto removed_mfa = store.load_mfa(other.account);
    CHECK_FALSE(removed_mfa.has_value());

    other.device = "another";
    CHECK_FALSE(store.finish_pairing("spare", *spare, used, {.recovery = true}, other, 100));
    CHECK_FALSE(store.add_pairing("after-recovery", other.account, 200));
    const auto blocked_save = store.store_vault(other.account, 0, "after recovery");
    CHECK_FALSE(blocked_save.has_value());
  }

  // -----------------------------------------------------------------------------------------------

  auto check_pairing_second_factors(DynamoStore& store, const MfaRecord& active,
                                    const DeviceRecord& newcomer) -> void
  {
    const auto first = store.load_pairing("first", 100);
    const auto second = store.load_pairing("second", 100);
    REQUIRE(first.has_value());
    REQUIRE(second.has_value());
    REQUIRE(store.finish_pairing("first", *first, active, {.step = 2}, newcomer, 100));
    const auto consumed = store.load_pairing("first", 100);
    CHECK_FALSE(consumed.has_value());

    auto other = newcomer;
    other.device = "other";
    CHECK_FALSE(store.finish_pairing("second", *second, active, {.step = 2}, other, 100));
    const auto used = store.load_mfa(newcomer.account);
    REQUIRE(used.has_value());
    CHECK(used->last_step == 2);
    CHECK_FALSE(store.finish_pairing("second", *second, used, {.step = 2}, other, 100));

    const auto missing_device = store.find_device(newcomer.account, other.device);
    CHECK_FALSE(missing_device.has_value());
    check_recovery(store, *used, *second, other);
  }
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("DynamoDB throttling is distinct from other store failures", "[dynamo_store]")
{
  using Error = Aws::DynamoDB::DynamoDBErrors;
  CHECK(sync::is_dynamo_throttling(Error::PROVISIONED_THROUGHPUT_EXCEEDED));
  CHECK(sync::is_dynamo_throttling(Error::THROTTLING));
  CHECK(sync::is_dynamo_throttling(Error::REQUEST_LIMIT_EXCEEDED));
  CHECK_FALSE(sync::is_dynamo_throttling(Error::LIMIT_EXCEEDED));
  CHECK_FALSE(sync::is_dynamo_throttling(Error::INTERNAL_FAILURE));

  const AwsSession aws;
  model::CancellationReason reasons[2];
  reasons[0].SetCode("ConditionalCheckFailed");
  reasons[1].SetCode("TransactionConflict");
  CHECK_FALSE(sync::is_dynamo_throttling(Error::TRANSACTION_CANCELED, reasons));
  reasons[1].SetCode("ThrottlingError");
  CHECK(sync::is_dynamo_throttling(Error::TRANSACTION_CANCELED, reasons));

  reasons[1].SetCode("ProvisionedThroughputExceeded");
  CHECK(sync::is_dynamo_throttling(Error::TRANSACTION_CANCELED, reasons));
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("DynamoDB persists sync state", "[dynamo_store]")
{
  if (!has_dynamo_endpoint())
  {
    SUCCEED("DynamoDB integration test not run: EPM_DYNAMODB_ENDPOINT is not set");
    return;
  }

  const AwsSession aws;
  const TestTable table;
  DynamoStore store(table.name);
  const auto keys = crypto::make_sign_keys();
  REQUIRE(keys.has_value());

  DeviceRecord device{.account = "account",
                      .device = "device",
                      .public_key = keys->public_key,
                      .added = 10,
                      .last_time = 11};

  check_account_creation(table, store, device);
  check_device_save(store, device);
  check_mfa_required(store, device.account);
  const sync::TotpSecret secret{};
  const MfaRecord mfa{
      .version = "active", .active = secret, .recovery_hash = "hash", .last_step = 1};
  REQUIRE(store.save_mfa(device.account, std::nullopt, mfa));
  check_vault_revisions(store, device.account);

  check_saved_device(store, device);
  check_vault_download(store, *keys, device);
  auto paired = device;
  paired.device = "paired";
  check_device_removal(store, paired);
  REQUIRE(store.add_pairing("expired", device.account, 20));
  const auto expired = store.load_pairing("expired", 20);
  CHECK_FALSE(expired.has_value());

  check_deleted_account(table, store, *keys, device, paired, mfa);
}

// -------------------------------------------------------------------------------------------------

TEST_CASE("DynamoDB atomically changes MFA, counts pairing failures and consumes second factors",
          "[dynamo_store]")
{
  if (!has_dynamo_endpoint())
  {
    SUCCEED("DynamoDB integration test not run: EPM_DYNAMODB_ENDPOINT is not set");
    return;
  }

  const AwsSession aws;
  const TestTable table;
  DynamoStore store(table.name);
  const DeviceRecord owner{.account = "account", .device = "owner"};
  auto newcomer = owner;
  newcomer.device = "newcomer";
  table.add_invite("invite");
  REQUIRE(store.create_account("invite", owner));

  const sync::TotpSecret secret{};
  const MfaRecord active{
      .version = "active", .active = secret, .recovery_hash = "hash", .last_step = 1};
  check_mfa_enrollment(store, owner.account, active, secret);
  check_pairing_attempts(store, active, newcomer);
  check_pairing_second_factors(store, active, newcomer);
}
