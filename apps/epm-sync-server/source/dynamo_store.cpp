#include "dynamo_store.hpp"

#include <charconv>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <utility>

#include <aws/dynamodb/model/DeleteItemRequest.h>
#include <aws/dynamodb/model/GetItemRequest.h>
#include <aws/dynamodb/model/PutItemRequest.h>
#include <aws/dynamodb/model/QueryRequest.h>
#include <aws/dynamodb/model/TransactWriteItemsRequest.h>
#include <aws/dynamodb/model/TransactionCanceledException.h>

// ---------------------------------------------------------------------------------------------------------------------

namespace
{
  namespace model = Aws::DynamoDB::Model;
  using Attributes = Aws::Map<Aws::String, model::AttributeValue>;

  auto required_table() -> std::string_view
  {
    const auto* table = std::getenv("EPM_TABLE");
    if (table == nullptr || *table == '\0')
    {
      throw std::runtime_error("EPM_TABLE is not set");
    }
    return table;
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto text(std::string_view value) -> model::AttributeValue
  {
    model::AttributeValue attribute;
    attribute.SetS(Aws::String(value));
    return attribute;
  }

  // -------------------------------------------------------------------------------------------------------------------

  template <class Integer>
  auto number(Integer value) -> model::AttributeValue
  {
    model::AttributeValue attribute;
    attribute.SetN(std::to_string(value).c_str());
    return attribute;
  }

  // -------------------------------------------------------------------------------------------------------------------

  template <class Integer>
  auto read_number(const Attributes& item, const char* name) -> Integer
  {
    const auto& text = item.at(name).GetN();
    Integer value{};
    const auto* end = text.data() + text.size();
    const auto [last, error] = std::from_chars(text.data(), end, value);
    if (error != std::errc{} || last != end)
    {
      throw std::runtime_error(std::string("Invalid DynamoDB number: ") + name);
    }
    return value;
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto key(std::string_view pk, std::string_view sk) -> Attributes
  {
    return {{"pk", text(pk)}, {"sk", text(sk)}};
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto account_key(std::string_view account) -> std::string
  {
    return "acct#" + std::string(account);
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto device_key(std::string_view device) -> std::string
  {
    return "dev#" + std::string(device);
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto device_item(const epm::sync::DeviceRecord& device) -> Attributes
  {
    auto item = key(account_key(device.account), device_key(device.device));
    model::AttributeValue public_key;
    public_key.SetB(Aws::Utils::ByteBuffer(reinterpret_cast<const unsigned char*>(device.public_key.data()),
                                           device.public_key.size()));
    item.emplace("public_key", std::move(public_key));
    item.emplace("added", number(device.added));
    item.emplace("last_time", number(device.last_time));
    item.emplace("minute", number(device.minute));
    item.emplace("count", number(device.count));
    return item;
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto read_device(std::string_view account, const Attributes& item) -> epm::sync::DeviceRecord
  {
    const auto& sk = item.at("sk").GetS();
    epm::sync::DeviceRecord device{.account = std::string(account), .device = std::string(sk.substr(4))};
    const auto& public_key = item.at("public_key").GetB();
    if (public_key.GetLength() != device.public_key.size())
    {
      throw std::runtime_error("Invalid DynamoDB device public key size");
    }
    std::memcpy(device.public_key.data(), public_key.GetUnderlyingData(), device.public_key.size());
    device.added = read_number<std::int64_t>(item, "added");
    device.last_time = read_number<std::int64_t>(item, "last_time");
    device.minute = read_number<std::int64_t>(item, "minute");
    device.count = read_number<std::uint32_t>(item, "count");
    return device;
  }

  // -------------------------------------------------------------------------------------------------------------------

  template <class Outcome>
  auto require_success(const Outcome& outcome, const char* operation) -> void
  {
    if (!outcome.IsSuccess())
    {
      throw std::runtime_error(std::string("DynamoDB ") + operation + ": " +
                               outcome.GetError().GetExceptionName().c_str());
    }
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto transact(const Aws::DynamoDB::DynamoDBClient& client, const model::TransactWriteItemsRequest& request,
                const char* operation) -> bool
  {
    const auto outcome = client.TransactWriteItems(request);
    if (outcome.IsSuccess())
    {
      return true;
    }
    auto error = outcome.GetError();
    if (error.GetErrorType() == Aws::DynamoDB::DynamoDBErrors::TRANSACTION_CANCELED)
    {
      const auto canceled = error.GetModeledError<model::TransactionCanceledException>();
      const auto& reasons = canceled.GetCancellationReasons();
      if (reasons.size() == request.GetTransactItems().size() && !reasons.empty() &&
          reasons.front().GetCode() == "ConditionalCheckFailed")
      {
        bool only_first = true;
        for (std::size_t i = 1; i < reasons.size(); ++i)
        {
          if (reasons[i].GetCode() != "None")
          {
            only_first = false;
            break;
          }
        }
        if (only_first)
        {
          return false;
        }
      }
      throw std::runtime_error(std::string("DynamoDB ") + operation + ": " + error.GetMessage().c_str());
    }
    throw std::runtime_error(std::string("DynamoDB ") + operation + ": " + error.GetExceptionName().c_str());
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto get_item(const Aws::DynamoDB::DynamoDBClient& client, const Aws::String& table, Attributes keys) -> Attributes
  {
    model::GetItemRequest request;
    request.WithTableName(table).WithKey(std::move(keys)).WithConsistentRead(true);
    const auto outcome = client.GetItem(request);
    require_success(outcome, "GetItem");
    return outcome.GetResult().GetItem();
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto delete_item(const Aws::DynamoDB::DynamoDBClient& client, const Aws::String& table, Attributes keys,
                   model::ReturnValue values = model::ReturnValue::NONE) -> Attributes
  {
    model::DeleteItemRequest request;
    request.WithTableName(table).WithKey(std::move(keys)).WithReturnValues(values);
    const auto outcome = client.DeleteItem(request);
    require_success(outcome, "DeleteItem");
    return outcome.GetResult().GetAttributes();
  }
}

// ---------------------------------------------------------------------------------------------------------------------

epm::sync::DynamoStore::DynamoStore() : DynamoStore(required_table())
{
}

// ---------------------------------------------------------------------------------------------------------------------

epm::sync::DynamoStore::DynamoStore(std::string_view table) : table_(table), client_(client_configuration())
{
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::sync::DynamoStore::client_configuration() -> Aws::DynamoDB::DynamoDBClientConfiguration
{
  Aws::DynamoDB::DynamoDBClientConfiguration config;
  if (const auto* region = std::getenv("AWS_REGION"); region != nullptr && *region != '\0')
  {
    config.region = region;
  }
  if (const auto* endpoint = std::getenv("EPM_DYNAMODB_ENDPOINT"); endpoint != nullptr && *endpoint != '\0')
  {
    config.endpointOverride = endpoint;
  }
  return config;
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::sync::DynamoStore::create_account(std::string_view invite_hash, const DeviceRecord& device) -> bool
{
  model::Delete invite;
  invite.WithTableName(table_)
      .WithKey(key("invite#" + std::string(invite_hash), "invite"))
      .WithConditionExpression("attribute_exists(pk)");
  auto head = key(account_key(device.account), "head");
  head.emplace("revision", number(0));
  model::Put new_head;
  new_head.WithTableName(table_).WithItem(std::move(head)).WithConditionExpression("attribute_not_exists(pk)");
  model::Put new_device;
  new_device.WithTableName(table_).WithItem(device_item(device)).WithConditionExpression("attribute_not_exists(pk)");

  model::TransactWriteItemsRequest request;
  request.AddTransactItems(model::TransactWriteItem{}.WithDelete(std::move(invite)))
      .AddTransactItems(model::TransactWriteItem{}.WithPut(std::move(new_head)))
      .AddTransactItems(model::TransactWriteItem{}.WithPut(std::move(new_device)));
  return transact(client_, request, "TransactWriteItems create account");
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::sync::DynamoStore::delete_account(std::string_view account, std::string_view caller) -> void
{
  const auto pk = account_key(account);
  delete_item(client_, table_, key(pk, "head"));
  delete_item(client_, table_, key(pk, "vault"));
  for (const auto& device : list_devices(account))
  {
    if (device.device != caller)
    {
      delete_item(client_, table_, key(pk, device_key(device.device)));
    }
  }
  delete_item(client_, table_, key(pk, device_key(caller)));
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::sync::DynamoStore::add_device(const DeviceRecord& device) -> bool
{
  model::ConditionCheck head;
  head.WithTableName(table_).WithKey(key(account_key(device.account), "head"))
      .WithConditionExpression("attribute_exists(pk)");
  model::Put new_device;
  new_device.WithTableName(table_).WithItem(device_item(device)).WithConditionExpression("attribute_not_exists(pk)");
  model::TransactWriteItemsRequest request;
  request.AddTransactItems(model::TransactWriteItem{}.WithConditionCheck(std::move(head)))
      .AddTransactItems(model::TransactWriteItem{}.WithPut(std::move(new_device)));
  return transact(client_, request, "TransactWriteItems add device");
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::sync::DynamoStore::find_device(std::string_view account, std::string_view device)
    -> std::optional<DeviceRecord>
{
  const auto item = get_item(client_, table_, key(account_key(account), device_key(device)));
  if (item.empty())
  {
    return std::nullopt;
  }
  return read_device(account, item);
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::sync::DynamoStore::save_device(const DeviceRecord& device) -> void
{
  model::PutItemRequest request;
  request.WithTableName(table_).WithItem(device_item(device)).WithConditionExpression("attribute_exists(pk)");
  require_success(client_.PutItem(request), "PutItem existing device");
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::sync::DynamoStore::list_devices(std::string_view account) -> std::vector<DeviceRecord>
{
  model::QueryRequest request;
  request.WithTableName(table_)
      .WithConsistentRead(true)
      .WithKeyConditionExpression("pk = :account AND begins_with(sk, :prefix)")
      .AddExpressionAttributeValues(":account", text(account_key(account)))
      .AddExpressionAttributeValues(":prefix", text("dev#"));

  std::vector<DeviceRecord> devices;
  do
  {
    const auto outcome = client_.Query(request);
    require_success(outcome, "Query devices");
    for (const auto& item : outcome.GetResult().GetItems())
    {
      devices.push_back(read_device(account, item));
    }
    request.SetExclusiveStartKey(outcome.GetResult().GetLastEvaluatedKey());
  } while (!request.GetExclusiveStartKey().empty());
  return devices;
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::sync::DynamoStore::remove_device(std::string_view account, std::string_view device) -> bool
{
  return !delete_item(client_, table_, key(account_key(account), device_key(device)), model::ReturnValue::ALL_OLD)
              .empty();
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::sync::DynamoStore::load_revision(std::string_view account) -> std::optional<std::uint64_t>
{
  const auto item = get_item(client_, table_, key(account_key(account), "head"));
  if (item.empty())
  {
    return std::nullopt;
  }
  return read_number<std::uint64_t>(item, "revision");
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::sync::DynamoStore::load_vault(std::string_view account) -> std::optional<VaultRecord>
{
  const auto item = get_item(client_, table_, key(account_key(account), "vault"));
  if (item.empty())
  {
    return std::nullopt;
  }
  return VaultRecord{read_number<std::uint64_t>(item, "revision"), std::string(item.at("blob").GetS())};
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::sync::DynamoStore::store_vault(std::string_view account, std::uint64_t base, std::string blob)
    -> std::optional<std::uint64_t>
{
  if (base == std::numeric_limits<std::uint64_t>::max())
  {
    return std::nullopt;
  }
  const auto pk = account_key(account);
  model::Update head;
  head.WithTableName(table_)
      .WithKey(key(pk, "head"))
      .WithConditionExpression("#revision = :base")
      .WithUpdateExpression("SET #revision = :next")
      .AddExpressionAttributeNames("#revision", "revision")
      .AddExpressionAttributeValues(":base", number(base))
      .AddExpressionAttributeValues(":next", number(base + 1));
  auto vault = key(pk, "vault");
  vault.emplace("revision", number(base + 1));
  vault.emplace("blob", text(blob));
  model::Put new_vault;
  new_vault.WithTableName(table_).WithItem(std::move(vault));
  model::TransactWriteItemsRequest request;
  request.AddTransactItems(model::TransactWriteItem{}.WithUpdate(std::move(head)))
      .AddTransactItems(model::TransactWriteItem{}.WithPut(std::move(new_vault)));
  if (!transact(client_, request, "TransactWriteItems store vault"))
  {
    return std::nullopt;
  }
  return base + 1;
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::sync::DynamoStore::add_pairing(std::string_view code_hash, std::string_view account, std::int64_t expires)
    -> void
{
  auto item = key("pair#" + std::string(code_hash), "pair");
  item.emplace("account", text(account));
  item.emplace("ttl", number(expires));
  model::PutItemRequest request;
  request.WithTableName(table_).WithItem(std::move(item));
  require_success(client_.PutItem(request), "PutItem pairing");
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::sync::DynamoStore::take_pairing(std::string_view code_hash, std::int64_t now) -> std::optional<std::string>
{
  const auto item =
      delete_item(client_, table_, key("pair#" + std::string(code_hash), "pair"), model::ReturnValue::ALL_OLD);
  if (item.empty() || read_number<std::int64_t>(item, "ttl") <= now)
  {
    return std::nullopt;
  }
  return std::string(item.at("account").GetS());
}
