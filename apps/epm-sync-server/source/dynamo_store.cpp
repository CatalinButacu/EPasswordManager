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

  auto secret_attribute(const epm::sync::TotpSecret& secret) -> model::AttributeValue
  {
    model::AttributeValue value;
    value.SetB(Aws::Utils::ByteBuffer(reinterpret_cast<const unsigned char*>(secret.data()), secret.size()));
    return value;
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto read_secret(const Attributes& item, const char* name) -> std::optional<epm::sync::TotpSecret>
  {
    const auto it = item.find(name);
    if (it == item.end())
    {
      return std::nullopt;
    }
    epm::sync::TotpSecret secret{};
    const auto& bytes = it->second.GetB();
    if (bytes.GetLength() != secret.size())
    {
      throw std::runtime_error("Invalid DynamoDB TOTP secret size");
    }
    std::memcpy(secret.data(), bytes.GetUnderlyingData(), secret.size());
    return secret;
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto require_head(const Aws::String& table, std::string_view account) -> model::ConditionCheck
  {
    model::ConditionCheck head;
    head.WithTableName(table)
        .WithKey(key(account_key(account), "head"))
        .WithConditionExpression("attribute_exists(pk)");
    return head;
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto require_active_mfa(const Aws::String& table, const std::string& pk) -> model::ConditionCheck
  {
    model::ConditionCheck mfa;
    mfa.WithTableName(table)
        .WithKey(key(pk, "mfa"))
        .WithConditionExpression("attribute_exists(#active)")
        .AddExpressionAttributeNames("#active", "active");
    return mfa;
  }

  // -------------------------------------------------------------------------------------------------------------------

  template <class Operation>
  auto expect_mfa(Operation& operation, const std::optional<epm::sync::MfaRecord>& expected) -> void
  {
    if (expected)
    {
      operation.WithConditionExpression("#version = :version AND last_step = :last")
          .AddExpressionAttributeNames("#version", "version")
          .AddExpressionAttributeValues(":version", text(expected->version))
          .AddExpressionAttributeValues(":last", number(expected->last_step));
    }
    else
    {
      operation.WithConditionExpression("attribute_not_exists(pk)");
    }
  }

  // -------------------------------------------------------------------------------------------------------------------

  template <class Operation>
  auto expect_pairing(Operation& operation, const epm::sync::PairingRecord& pairing) -> void
  {
    operation.WithConditionExpression("#account = :account AND #ttl = :expires AND failures = :failures")
        .AddExpressionAttributeNames("#account", "account")
        .AddExpressionAttributeNames("#ttl", "ttl")
        .AddExpressionAttributeValues(":account", text(pairing.account))
        .AddExpressionAttributeValues(":expires", number(pairing.expires))
        .AddExpressionAttributeValues(":failures", number(pairing.failures));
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
                const char* operation, std::size_t conditional_checks = 1, bool retry_conflict = false) -> bool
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
      if (reasons.size() == request.GetTransactItems().size())
      {
        bool retry = false;
        for (std::size_t i = 0; i < reasons.size(); ++i)
        {
          const auto& code = reasons[i].GetCode();
          if ((i < conditional_checks && code == "ConditionalCheckFailed") ||
              (retry_conflict && code == "TransactionConflict"))
          {
            retry = true;
          }
          else if (code != "None")
          {
            retry = false;
            break;
          }
        }
        if (retry)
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
  delete_item(client_, table_, key(pk, "mfa"));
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

auto epm::sync::DynamoStore::save_device(const DeviceRecord& device, std::int64_t previous_time) -> bool
{
  if (device.last_time <= previous_time)
  {
    return false;
  }
  model::PutItemRequest request;
  request.WithTableName(table_)
      .WithItem(device_item(device))
      .WithConditionExpression("last_time = :previous")
      .AddExpressionAttributeValues(":previous", number(previous_time));
  const auto outcome = client_.PutItem(request);
  if (!outcome.IsSuccess() &&
      outcome.GetError().GetErrorType() == Aws::DynamoDB::DynamoDBErrors::CONDITIONAL_CHECK_FAILED)
  {
    return false;
  }
  require_success(outcome, "PutItem existing device");
  return true;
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
      .AddTransactItems(model::TransactWriteItem{}.WithConditionCheck(require_active_mfa(table_, pk)))
      .AddTransactItems(model::TransactWriteItem{}.WithPut(std::move(new_vault)));
  if (!transact(client_, request, "TransactWriteItems store vault", 2))
  {
    return std::nullopt;
  }
  return base + 1;
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::sync::DynamoStore::load_mfa(std::string_view account) -> std::optional<MfaRecord>
{
  const auto item = get_item(client_, table_, key(account_key(account), "mfa"));
  if (item.empty())
  {
    return std::nullopt;
  }
  const auto recovery = item.find("recovery_hash");
  return MfaRecord{.version = std::string(item.at("version").GetS()),
                   .pending = read_secret(item, "pending"),
                   .active = read_secret(item, "active"),
                   .recovery_hash = recovery == item.end() ? std::string{} : std::string(recovery->second.GetS()),
                   .last_step = read_number<std::int64_t>(item, "last_step")};
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::sync::DynamoStore::save_mfa(std::string_view account, const std::optional<MfaRecord>& expected,
                                      const MfaRecord& next) -> bool
{
  if (next.version.empty() || (expected && (next.version == expected->version || next.last_step < expected->last_step)))
  {
    return false;
  }
  auto item = key(account_key(account), "mfa");
  item.emplace("version", text(next.version));
  item.emplace("last_step", number(next.last_step));
  if (next.pending)
  {
    item.emplace("pending", secret_attribute(*next.pending));
  }
  if (next.active)
  {
    item.emplace("active", secret_attribute(*next.active));
  }
  if (!next.recovery_hash.empty())
  {
    item.emplace("recovery_hash", text(next.recovery_hash));
  }
  model::Put put;
  put.WithTableName(table_).WithItem(std::move(item));
  expect_mfa(put, expected);
  model::TransactWriteItemsRequest request;
  request.AddTransactItems(model::TransactWriteItem{}.WithConditionCheck(require_head(table_, account)))
      .AddTransactItems(model::TransactWriteItem{}.WithPut(std::move(put)));
  return transact(client_, request, "TransactWriteItems save MFA", 2, true);
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::sync::DynamoStore::add_pairing(std::string_view code_hash, std::string_view account, std::int64_t expires)
    -> bool
{
  auto item = key("pair#" + std::string(code_hash), "pair");
  item.emplace("account", text(account));
  item.emplace("ttl", number(expires));
  item.emplace("failures", number(0));
  model::Put put;
  put.WithTableName(table_).WithItem(std::move(item)).WithConditionExpression("attribute_not_exists(pk)");
  model::TransactWriteItemsRequest request;
  request.AddTransactItems(model::TransactWriteItem{}.WithConditionCheck(require_head(table_, account)))
      .AddTransactItems(model::TransactWriteItem{}.WithConditionCheck(require_active_mfa(table_, account_key(account))))
      .AddTransactItems(model::TransactWriteItem{}.WithPut(std::move(put)));
  return transact(client_, request, "TransactWriteItems add pairing", 2);
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::sync::DynamoStore::load_pairing(std::string_view code_hash, std::int64_t now)
    -> std::optional<PairingRecord>
{
  const auto item = get_item(client_, table_, key("pair#" + std::string(code_hash), "pair"));
  if (item.empty())
  {
    return std::nullopt;
  }
  const auto expires = read_number<std::int64_t>(item, "ttl");
  if (expires <= now)
  {
    return std::nullopt;
  }
  return PairingRecord{std::string(item.at("account").GetS()), expires, read_number<std::uint32_t>(item, "failures")};
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::sync::DynamoStore::finish_pairing(std::string_view code_hash, const PairingRecord& pairing,
                                            const std::optional<MfaRecord>& mfa, const PairingUse& use,
                                            const DeviceRecord& device, std::int64_t now) -> bool
{
  const bool accepted = use.step || use.recovery;
  if (pairing.expires <= now)
  {
    return false;
  }
  if (accepted &&
      (!mfa || !mfa->active || device.account != pairing.account ||
       (use.step && (*use.step <= mfa->last_step || use.recovery)) || (use.recovery && mfa->recovery_hash.empty())))
  {
    return false;
  }
  const auto mfa_key = key(account_key(pairing.account), "mfa");
  const auto pair_key = key("pair#" + std::string(code_hash), "pair");
  model::TransactWriteItemsRequest request;
  request.AddTransactItems(model::TransactWriteItem{}.WithConditionCheck(require_head(table_, pairing.account)));
  if (use.step)
  {
    model::Update update;
    update.WithTableName(table_).WithKey(mfa_key)
        .WithUpdateExpression("SET last_step = :step")
        .AddExpressionAttributeValues(":step", number(*use.step));
    expect_mfa(update, mfa);
    request.AddTransactItems(model::TransactWriteItem{}.WithUpdate(std::move(update)));
  }
  else if (use.recovery)
  {
    model::Delete remove;
    remove.WithTableName(table_).WithKey(mfa_key);
    expect_mfa(remove, mfa);
    request.AddTransactItems(model::TransactWriteItem{}.WithDelete(std::move(remove)));
  }
  else
  {
    model::ConditionCheck check;
    check.WithTableName(table_).WithKey(mfa_key);
    expect_mfa(check, mfa);
    request.AddTransactItems(model::TransactWriteItem{}.WithConditionCheck(std::move(check)));
  }
  if (accepted || pairing.failures >= max_pairing_failures - 1)
  {
    model::Delete remove;
    remove.WithTableName(table_).WithKey(pair_key);
    expect_pairing(remove, pairing);
    request.AddTransactItems(model::TransactWriteItem{}.WithDelete(std::move(remove)));
  }
  else
  {
    model::Update update;
    update.WithTableName(table_).WithKey(pair_key)
        .WithUpdateExpression("SET failures = :next")
        .AddExpressionAttributeValues(":next", number(pairing.failures + 1));
    expect_pairing(update, pairing);
    request.AddTransactItems(model::TransactWriteItem{}.WithUpdate(std::move(update)));
  }
  if (accepted)
  {
    model::Put put;
    put.WithTableName(table_).WithItem(device_item(device)).WithConditionExpression("attribute_not_exists(pk)");
    request.AddTransactItems(model::TransactWriteItem{}.WithPut(std::move(put)));
  }
  return transact(client_, request, "TransactWriteItems finish pairing", 3, true);
}
