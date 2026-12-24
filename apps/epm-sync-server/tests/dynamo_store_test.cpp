#include <cstdlib>
#include <random>

#include "dynamo_store.hpp"
#include <aws/core/Aws.h>
#include <aws/dynamodb/model/CreateTableRequest.h>
#include <aws/dynamodb/model/DeleteTableRequest.h>
#include <catch2/catch_test_macros.hpp>

namespace
{
  namespace model = Aws::DynamoDB::Model;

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
  };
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

  epm::sync::DeviceRecord device{.account = "account", .device = "device", .added = 10, .last_time = 11};
  device.public_key.front() = std::byte{0xff};
  REQUIRE(store.add_device(device));
  CHECK_FALSE(store.add_device(device));
  const auto found = store.find_device(device.account, device.device);
  REQUIRE(found.has_value());
  CHECK(found->public_key == device.public_key);
  CHECK(found->added == 10);
  CHECK(found->last_time == 11);

  device.last_time = 125;
  device.minute = 2;
  device.count = 1;
  store.save_device(device);

  CHECK_FALSE(store.load_vault(device.account).has_value());
  REQUIRE(store.store_vault(device.account, 0, "first") == 1);
  CHECK_FALSE(store.store_vault(device.account, 0, "duplicate").has_value());
  REQUIRE(store.store_vault(device.account, 1, "second") == 2);
  CHECK_FALSE(store.store_vault(device.account, 1, "stale").has_value());
  const auto vault = store.load_vault(device.account);
  REQUIRE(vault.has_value());
  CHECK(vault->revision == 2);
  CHECK(vault->blob == "second");

  const auto devices = store.list_devices(device.account);
  REQUIRE(devices.size() == 1);
  CHECK(devices.front().account == device.account);
  CHECK(devices.front().device == device.device);
  CHECK(devices.front().last_time == 125);
  CHECK(devices.front().minute == 2);
  CHECK(devices.front().count == 1);
  CHECK(store.remove_device(device.account, device.device));
  CHECK_FALSE(store.remove_device(device.account, device.device));
  CHECK_FALSE(store.find_device(device.account, device.device).has_value());

  store.add_pairing("valid", device.account, 20);
  CHECK(store.take_pairing("valid", 19) == device.account);
  CHECK_FALSE(store.take_pairing("valid", 19).has_value());
  store.add_pairing("expired", device.account, 20);
  CHECK_FALSE(store.take_pairing("expired", 20).has_value());
  CHECK_FALSE(store.take_pairing("expired", 19).has_value());

  CHECK_FALSE(store.count_new_account(1, 0));
  CHECK(store.count_new_account(1, 2));
  CHECK(store.count_new_account(1, 2));
  CHECK_FALSE(store.count_new_account(1, 2));
}
