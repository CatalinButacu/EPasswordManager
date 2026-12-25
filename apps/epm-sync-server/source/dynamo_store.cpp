#include "dynamo_store.hpp"

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <utility>

#include <aws/core/client/DefaultRetryStrategy.h>
#include <aws/dynamodb/model/DeleteItemRequest.h>
#include <aws/dynamodb/model/GetItemRequest.h>
#include <aws/dynamodb/model/PutItemRequest.h>
#include <aws/dynamodb/model/QueryRequest.h>
#include <aws/dynamodb/model/TransactWriteItemsRequest.h>
#include <aws/dynamodb/model/TransactionCanceledException.h>

// -------------------------------------------------------------------------------------------------

namespace
{
  namespace model = Aws::DynamoDB::Model;
  using Attributes = Aws::Map<Aws::String, model::AttributeValue>;
  using DynamoClient = Aws::DynamoDB::DynamoDBClient;
  using DynamoError = Aws::DynamoDB::DynamoDBErrors;
  using Transaction = model::TransactWriteItemsRequest;
  using WriteItem = model::TransactWriteItem;
  using ExpectedMfa = std::optional<epm::sync::MfaRecord>;

  auto required_table() -> std::string_view
  {
    const auto* table = std::getenv("EPM_TABLE");
    if (table == nullptr || *table == '\0')
    {
      throw std::runtime_error("EPM_TABLE is not set");
    }

    return table;
  }

  // -----------------------------------------------------------------------------------------------

  auto text(std::string_view value) -> model::AttributeValue
  {
    model::AttributeValue attribute;
    attribute.SetS(Aws::String(value));
    return attribute;
  }

  // -----------------------------------------------------------------------------------------------

  auto read_text(const model::AttributeValue& attribute) -> std::string
  {
    return std::string(attribute.GetS());
  }

  // -----------------------------------------------------------------------------------------------

  template <class Integer>
  auto number(Integer value) -> model::AttributeValue
  {
    model::AttributeValue attribute;
    const auto decimal = std::to_string(value);
    attribute.SetN(decimal.c_str());
    return attribute;
  }

  // -----------------------------------------------------------------------------------------------

  template <class Integer>
  auto read_number(const Attributes& item, const char* name) -> Integer
  {
    const auto& attribute = item.at(name);
    const auto& text = attribute.GetN();
    Integer value{};
    const auto* begin = text.data();
    const auto* end = begin + text.size();
    const auto [last, error] = std::from_chars(begin, end, value);

    if (error != std::errc{} || last != end)
    {
      throw std::runtime_error(std::string("Invalid DynamoDB number: ") + name);
    }
    return value;
  }

  // -----------------------------------------------------------------------------------------------

  auto key(std::string_view pk, std::string_view sk) -> Attributes
  {
    return {{"pk", text(pk)}, {"sk", text(sk)}};
  }

  // -----------------------------------------------------------------------------------------------

  auto account_key(std::string_view account) -> std::string
  {
    return "acct#" + std::string(account);
  }

  // -----------------------------------------------------------------------------------------------

  auto device_key(std::string_view device) -> std::string
  {
    return "dev#" + std::string(device);
  }

  // -----------------------------------------------------------------------------------------------

  auto device_item(const epm::sync::DeviceRecord& device) -> Attributes
  {
    auto item = key(account_key(device.account), device_key(device.device));
    model::AttributeValue public_key;
    public_key.SetB(Aws::Utils::ByteBuffer(
        reinterpret_cast<const unsigned char*>(device.public_key.data()),
        device.public_key.size()));
    item.emplace("public_key", std::move(public_key));

    item.emplace("added", number(device.added));
    item.emplace("last_time", number(device.last_time));
    item.emplace("minute", number(device.minute));
    item.emplace("count", number(device.count));
    return item;
  }

  // -----------------------------------------------------------------------------------------------

  auto read_device(std::string_view account, const Attributes& item) -> epm::sync::DeviceRecord
  {
    const auto& sort_key = item.at("sk");
    const auto& sk = sort_key.GetS();
    epm::sync::DeviceRecord device{.account = std::string(account),
                                   .device = std::string(sk.substr(4))};
    const auto& attribute = item.at("public_key");
    const auto& public_key = attribute.GetB();
    const auto size = device.public_key.size();

    if (public_key.GetLength() != size)
    {
      throw std::runtime_error("Invalid DynamoDB device public key size");
    }
    std::memcpy(device.public_key.data(), public_key.GetUnderlyingData(), size);

    device.added = read_number<std::int64_t>(item, "added");
    device.last_time = read_number<std::int64_t>(item, "last_time");
    device.minute = read_number<std::int64_t>(item, "minute");
    device.count = read_number<std::uint32_t>(item, "count");
    return device;
  }

  // -----------------------------------------------------------------------------------------------

  auto new_device_put(const Aws::String& table, const epm::sync::DeviceRecord& device) -> model::Put
  {
    model::Put put;
    put.SetTableName(table);
    put.SetItem(device_item(device));
    put.SetConditionExpression("attribute_not_exists(pk)");
    return put;
  }

  // -----------------------------------------------------------------------------------------------

  auto secret_attribute(const epm::sync::TotpSecret& secret) -> model::AttributeValue
  {
    model::AttributeValue value;
    value.SetB(Aws::Utils::ByteBuffer(reinterpret_cast<const unsigned char*>(secret.data()),
                                      secret.size()));
    return value;
  }

  // -----------------------------------------------------------------------------------------------

  auto read_secret(const Attributes& item, const char* name) -> std::optional<epm::sync::TotpSecret>
  {
    const auto it = item.find(name);
    if (it == item.end())
    {
      return std::nullopt;
    }

    epm::sync::TotpSecret secret{};
    const auto& bytes = it->second.GetB();
    const auto size = secret.size();
    if (bytes.GetLength() != size)
    {
      throw std::runtime_error("Invalid DynamoDB TOTP secret size");
    }

    std::memcpy(secret.data(), bytes.GetUnderlyingData(), size);
    return secret;
  }

  // -----------------------------------------------------------------------------------------------

  auto require_head(const Aws::String& table, std::string_view account) -> model::ConditionCheck
  {
    model::ConditionCheck head;
    head.SetTableName(table);
    head.SetKey(key(account_key(account), "head"));
    head.SetConditionExpression("attribute_exists(pk)");
    return head;
  }

  // -----------------------------------------------------------------------------------------------

  auto require_active_mfa(const Aws::String& table, const std::string& pk) -> model::ConditionCheck
  {
    model::ConditionCheck mfa;
    mfa.SetTableName(table);
    mfa.SetKey(key(pk, "mfa"));
    mfa.SetConditionExpression("attribute_exists(#active)");
    mfa.AddExpressionAttributeNames("#active", "active");
    return mfa;
  }

  // -----------------------------------------------------------------------------------------------

  template <class Operation>
  auto expect_mfa(Operation& operation, const ExpectedMfa& expected) -> void
  {
    if (expected)
    {
      operation.SetConditionExpression("#version = :version AND last_step = :last");
      operation.AddExpressionAttributeNames("#version", "version");
      operation.AddExpressionAttributeValues(":version", text(expected->version));
      operation.AddExpressionAttributeValues(":last", number(expected->last_step));
    }
    else
    {
      operation.SetConditionExpression("attribute_not_exists(pk)");
    }
  }

  // -----------------------------------------------------------------------------------------------

  template <class Operation>
  auto expect_pairing(Operation& operation, const epm::sync::PairingRecord& pairing) -> void
  {
    operation.SetConditionExpression(
        "#account = :account AND #ttl = :expires AND failures = :failures");
    operation.AddExpressionAttributeNames("#account", "account");
    operation.AddExpressionAttributeNames("#ttl", "ttl");
    operation.AddExpressionAttributeValues(":account", text(pairing.account));
    operation.AddExpressionAttributeValues(":expires", number(pairing.expires));
    operation.AddExpressionAttributeValues(":failures", number(pairing.failures));
  }

  // -----------------------------------------------------------------------------------------------

  auto valid_second_factor(const ExpectedMfa& mfa, const epm::sync::PairingUse& use,
                           const epm::sync::PairingRecord& pairing,
                           const epm::sync::DeviceRecord& device) -> bool
  {
    if (!mfa || !mfa->active || device.account != pairing.account)
    {
      return false;
    }
    if (use.step && (*use.step <= mfa->last_step || use.recovery))
    {
      return false;
    }

    return !use.recovery || !mfa->recovery_hash.empty();
  }

  // -----------------------------------------------------------------------------------------------

  auto append_mfa_use(Transaction& request, const Aws::String& table, const Attributes& keys,
                      const ExpectedMfa& mfa, const epm::sync::PairingUse& use) -> void
  {
    if (use.step)
    {
      model::Update update;
      update.SetTableName(table);
      update.SetKey(keys);
      update.SetUpdateExpression("SET last_step = :step");
      update.AddExpressionAttributeValues(":step", number(*use.step));
      expect_mfa(update, mfa);

      request.AddTransactItems(WriteItem{}.WithUpdate(std::move(update)));
      return;
    }

    if (use.recovery)
    {
      model::Delete remove;
      remove.SetTableName(table);
      remove.SetKey(keys);
      expect_mfa(remove, mfa);
      request.AddTransactItems(WriteItem{}.WithDelete(std::move(remove)));
      return;
    }

    model::ConditionCheck check;
    check.SetTableName(table);
    check.SetKey(keys);
    expect_mfa(check, mfa);
    request.AddTransactItems(WriteItem{}.WithConditionCheck(std::move(check)));
  }

  // -----------------------------------------------------------------------------------------------

  auto append_pairing_use(Transaction& request, const Aws::String& table, const Attributes& keys,
                          const epm::sync::PairingRecord& pairing, bool accepted) -> void
  {
    if (accepted || pairing.failures >= epm::sync::max_pairing_failures - 1)
    {
      model::Delete remove;
      remove.SetTableName(table);
      remove.SetKey(keys);
      expect_pairing(remove, pairing);
      request.AddTransactItems(WriteItem{}.WithDelete(std::move(remove)));
      return;
    }

    model::Update update;
    update.SetTableName(table);
    update.SetKey(keys);
    update.SetUpdateExpression("SET failures = :next");
    update.AddExpressionAttributeValues(":next", number(pairing.failures + 1));
    expect_pairing(update, pairing);
    request.AddTransactItems(WriteItem{}.WithUpdate(std::move(update)));
  }

  // -----------------------------------------------------------------------------------------------

  auto mfa_item(std::string_view account, const epm::sync::MfaRecord& mfa) -> Attributes
  {
    auto item = key(account_key(account), "mfa");
    item.emplace("version", text(mfa.version));
    item.emplace("last_step", number(mfa.last_step));
    if (mfa.pending)
    {
      item.emplace("pending", secret_attribute(*mfa.pending));
    }

    if (mfa.active)
    {
      item.emplace("active", secret_attribute(*mfa.active));
    }
    if (!mfa.recovery_hash.empty())
    {
      item.emplace("recovery_hash", text(mfa.recovery_hash));
    }

    return item;
  }

  // -----------------------------------------------------------------------------------------------

  template <class Outcome>
  auto require_success(const Outcome& outcome, const char* operation) -> void
  {
    if (!outcome.IsSuccess())
    {
      const auto& error = outcome.GetError();
      const auto& name = error.GetExceptionName();
      const auto* detail = name.c_str();
      if (epm::sync::is_dynamo_throttling(error.GetErrorType()))
      {
        throw epm::sync::StoreBusy(detail);
      }
      throw std::runtime_error(std::string("DynamoDB ") + operation + ": " + detail);
    }
  }

  // -----------------------------------------------------------------------------------------------

  auto can_retry(const Aws::Vector<model::CancellationReason>& reasons,
                 std::size_t conditional_checks, bool retry_conflict) -> bool
  {
    bool retry = false;
    const auto count = reasons.size();
    for (std::size_t i = 0; i < count; ++i)
    {
      const auto& code = reasons[i].GetCode();

      if ((i < conditional_checks && code == "ConditionalCheckFailed") ||
          (retry_conflict && code == "TransactionConflict"))
      {
        retry = true;
      }
      else if (code != "None")
      {
        return false;
      }
    }

    return retry;
  }

  // -----------------------------------------------------------------------------------------------

  auto transact(const DynamoClient& client, const Transaction& request, const char* operation,
                std::size_t conditional_checks = 1, bool retry_conflict = false) -> bool
  {
    const auto outcome = client.TransactWriteItems(request);
    if (outcome.IsSuccess())
    {
      return true;
    }

    auto error = outcome.GetError();
    if (error.GetErrorType() == DynamoError::TRANSACTION_CANCELED)
    {
      const auto canceled = error.GetModeledError<model::TransactionCanceledException>();
      const auto& reasons = canceled.GetCancellationReasons();
      if (epm::sync::is_dynamo_throttling(DynamoError::TRANSACTION_CANCELED, reasons))
      {
        throw epm::sync::StoreBusy("DynamoDB transaction throttled");
      }

      const auto& items = request.GetTransactItems();
      const auto item_count = items.size();
      const auto reason_count = reasons.size();

      if (reason_count == item_count && can_retry(reasons, conditional_checks, retry_conflict))
      {
        return false;
      }

      const auto& message = error.GetMessage();
      const auto* detail = message.c_str();
      throw std::runtime_error(std::string("DynamoDB ") + operation + ": " + detail);
    }

    require_success(outcome, operation);
    return true;
  }

  // -----------------------------------------------------------------------------------------------

  auto get_item(const DynamoClient& client, const Aws::String& table, Attributes keys) -> Attributes
  {
    model::GetItemRequest request;
    request.SetTableName(table);
    request.SetKey(std::move(keys));
    request.SetConsistentRead(true);

    const auto outcome = client.GetItem(request);
    require_success(outcome, "GetItem");
    const auto& result = outcome.GetResult();
    return result.GetItem();
  }

  // -----------------------------------------------------------------------------------------------

  auto delete_item(const DynamoClient& client, const Aws::String& table, Attributes keys,
                   model::ReturnValue values = model::ReturnValue::NONE) -> Attributes
  {
    model::DeleteItemRequest request;
    request.SetTableName(table);
    request.SetKey(std::move(keys));
    request.SetReturnValues(values);

    const auto outcome = client.DeleteItem(request);
    require_success(outcome, "DeleteItem");
    const auto& result = outcome.GetResult();
    return result.GetAttributes();
  }
}

// -------------------------------------------------------------------------------------------------

auto epm::sync::is_dynamo_throttling(DynamoError error,
                                   std::span<const model::CancellationReason> reasons) -> bool
{
  if (error == DynamoError::PROVISIONED_THROUGHPUT_EXCEEDED ||
      error == DynamoError::THROTTLING || error == DynamoError::REQUEST_LIMIT_EXCEEDED)
  {
    return true;
  }

  const auto throttled = [](const model::CancellationReason& reason) -> bool
  {
    const auto& code = reason.GetCode();
    return code == "ThrottlingError" || code == "ProvisionedThroughputExceeded";
  };
  return error == DynamoError::TRANSACTION_CANCELED && std::ranges::any_of(reasons, throttled);
}

// -------------------------------------------------------------------------------------------------

epm::sync::DynamoStore::DynamoStore() : DynamoStore(required_table())
{
}

// -------------------------------------------------------------------------------------------------

epm::sync::DynamoStore::DynamoStore(std::string_view table)
    : table_(table), client_{client_configuration()}
{
}

// -------------------------------------------------------------------------------------------------

auto epm::sync::DynamoStore::client_configuration() -> Aws::DynamoDB::DynamoDBClientConfiguration
{
  Aws::DynamoDB::DynamoDBClientConfiguration config;
  config.retryStrategy = Aws::MakeShared<Aws::Client::DefaultRetryStrategy>("epm-dynamo", 0);
  config.httpRequestTimeoutMs = 1'000;
  if (const auto* region = std::getenv("AWS_REGION"); region != nullptr && *region != '\0')
  {
    config.region = region;
  }

  if (const auto* endpoint = std::getenv("EPM_DYNAMODB_ENDPOINT");
      endpoint != nullptr && *endpoint != '\0')
  {
    config.endpointOverride = endpoint;
  }
  return config;
}

// -------------------------------------------------------------------------------------------------

auto epm::sync::DynamoStore::create_account(std::string_view invite_hash,
                                            const DeviceRecord& device) -> bool
{
  model::Delete invite;
  invite.SetTableName(table_);
  invite.SetKey(key("invite#" + std::string(invite_hash), "invite"));
  invite.SetConditionExpression("attribute_exists(pk)");

  auto head = key(account_key(device.account), "head");
  head.emplace("revision", number(0));
  model::Put new_head;
  new_head.SetTableName(table_);
  new_head.SetItem(std::move(head));
  new_head.SetConditionExpression("attribute_not_exists(pk)");
  auto new_device = new_device_put(table_, device);

  Transaction request;
  request.AddTransactItems(WriteItem{}.WithDelete(std::move(invite)));
  request.AddTransactItems(WriteItem{}.WithPut(std::move(new_head)));
  request.AddTransactItems(WriteItem{}.WithPut(std::move(new_device)));
  return transact(client_, request, "TransactWriteItems create account");
}

// -------------------------------------------------------------------------------------------------

auto epm::sync::DynamoStore::delete_account(std::string_view account, std::string_view caller)
    -> void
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

// -------------------------------------------------------------------------------------------------

auto epm::sync::DynamoStore::add_device(const DeviceRecord& device) -> bool
{
  auto head = require_head(table_, device.account);
  auto new_device = new_device_put(table_, device);

  Transaction request;
  request.AddTransactItems(WriteItem{}.WithConditionCheck(std::move(head)));
  request.AddTransactItems(WriteItem{}.WithPut(std::move(new_device)));
  return transact(client_, request, "TransactWriteItems add device");
}

// -------------------------------------------------------------------------------------------------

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

// -------------------------------------------------------------------------------------------------

auto epm::sync::DynamoStore::save_device(const DeviceRecord& device, std::int64_t previous_time)
    -> bool
{
  if (device.last_time <= previous_time)
  {
    return false;
  }

  model::PutItemRequest request;
  request.SetTableName(table_);
  request.SetItem(device_item(device));
  request.SetConditionExpression("last_time = :previous");
  request.AddExpressionAttributeValues(":previous", number(previous_time));

  const auto outcome = client_.PutItem(request);
  if (!outcome.IsSuccess())
  {
    const auto& error = outcome.GetError();
    if (error.GetErrorType() == DynamoError::CONDITIONAL_CHECK_FAILED)
    {
      return false;
    }
  }

  require_success(outcome, "PutItem existing device");
  return true;
}

// -------------------------------------------------------------------------------------------------

auto epm::sync::DynamoStore::list_devices(std::string_view account) -> std::vector<DeviceRecord>
{
  model::QueryRequest request;
  request.SetTableName(table_);
  request.SetConsistentRead(true);
  request.SetKeyConditionExpression("pk = :account AND begins_with(sk, :prefix)");
  request.AddExpressionAttributeValues(":account", text(account_key(account)));
  request.AddExpressionAttributeValues(":prefix", text("dev#"));

  std::vector<DeviceRecord> devices;
  for (;;)
  {
    const auto outcome = client_.Query(request);
    require_success(outcome, "Query devices");
    const auto& result = outcome.GetResult();
    for (const auto& item : result.GetItems())
    {
      devices.push_back(read_device(account, item));
    }

    request.SetExclusiveStartKey(result.GetLastEvaluatedKey());
    const auto& start = request.GetExclusiveStartKey();
    if (start.empty())
    {
      return devices;
    }
  }
}

// -------------------------------------------------------------------------------------------------

auto epm::sync::DynamoStore::remove_device(std::string_view account, std::string_view device)
    -> bool
{
  const auto removed = delete_item(client_, table_, key(account_key(account), device_key(device)),
                                   model::ReturnValue::ALL_OLD);
  return !removed.empty();
}

// -------------------------------------------------------------------------------------------------

auto epm::sync::DynamoStore::load_revision(std::string_view account) -> std::optional<std::uint64_t>
{
  const auto item = get_item(client_, table_, key(account_key(account), "head"));
  if (item.empty())
  {
    return std::nullopt;
  }
  return read_number<std::uint64_t>(item, "revision");
}

// -------------------------------------------------------------------------------------------------

auto epm::sync::DynamoStore::load_vault(std::string_view account) -> std::optional<VaultRecord>
{
  const auto item = get_item(client_, table_, key(account_key(account), "vault"));
  if (item.empty())
  {
    return std::nullopt;
  }

  const auto revision = read_number<std::uint64_t>(item, "revision");
  const auto& blob = item.at("blob");
  return VaultRecord{revision, std::string(blob.GetS())};
}

// -------------------------------------------------------------------------------------------------

auto epm::sync::DynamoStore::store_vault(std::string_view account, std::uint64_t base,
                                        std::string blob) -> std::optional<std::uint64_t>
{
  if (base == std::numeric_limits<std::uint64_t>::max())
  {
    return std::nullopt;
  }

  const auto next = base + 1;
  const auto pk = account_key(account);
  model::Update head;
  head.SetTableName(table_);
  head.SetKey(key(pk, "head"));
  head.SetConditionExpression("#revision = :base");
  head.SetUpdateExpression("SET #revision = :next");
  head.AddExpressionAttributeNames("#revision", "revision");

  head.AddExpressionAttributeValues(":base", number(base));
  head.AddExpressionAttributeValues(":next", number(next));
  auto vault = key(pk, "vault");
  vault.emplace("revision", number(next));
  vault.emplace("blob", text(blob));
  model::Put new_vault;
  new_vault.SetTableName(table_);
  new_vault.SetItem(std::move(vault));

  Transaction request;
  request.AddTransactItems(WriteItem{}.WithUpdate(std::move(head)));
  request.AddTransactItems(WriteItem{}.WithConditionCheck(require_active_mfa(table_, pk)));
  request.AddTransactItems(WriteItem{}.WithPut(std::move(new_vault)));
  if (!transact(client_, request, "TransactWriteItems store vault", 2))
  {
    return std::nullopt;
  }

  return next;
}

// -------------------------------------------------------------------------------------------------

auto epm::sync::DynamoStore::load_mfa(std::string_view account) -> std::optional<MfaRecord>
{
  const auto item = get_item(client_, table_, key(account_key(account), "mfa"));
  if (item.empty())
  {
    return std::nullopt;
  }

  const auto recovery = item.find("recovery_hash");
  const auto end = item.end();
  return MfaRecord{.version = read_text(item.at("version")),
                   .pending = read_secret(item, "pending"),
                   .active = read_secret(item, "active"),
                   .recovery_hash = recovery == end ? std::string{} : read_text(recovery->second),
                   .last_step = read_number<std::int64_t>(item, "last_step")};
}

// -------------------------------------------------------------------------------------------------

auto epm::sync::DynamoStore::save_mfa(std::string_view account, const ExpectedMfa& expected,
                                      const MfaRecord& next) -> bool
{
  if (next.version.empty() ||
      (expected && (next.version == expected->version || next.last_step < expected->last_step)))
  {
    return false;
  }

  auto item = mfa_item(account, next);
  model::Put put;
  put.SetTableName(table_);
  put.SetItem(std::move(item));
  expect_mfa(put, expected);

  Transaction request;
  request.AddTransactItems(WriteItem{}.WithConditionCheck(require_head(table_, account)));
  request.AddTransactItems(WriteItem{}.WithPut(std::move(put)));
  return transact(client_, request, "TransactWriteItems save MFA", 2, true);
}

// -------------------------------------------------------------------------------------------------

auto epm::sync::DynamoStore::add_pairing(std::string_view code_hash, std::string_view account,
                                        std::int64_t expires) -> bool
{
  auto item = key("pair#" + std::string(code_hash), "pair");
  item.emplace("account", text(account));
  item.emplace("ttl", number(expires));
  item.emplace("failures", number(0));

  model::Put put;
  put.SetTableName(table_);
  put.SetItem(std::move(item));
  put.SetConditionExpression("attribute_not_exists(pk)");

  Transaction request;
  request.AddTransactItems(WriteItem{}.WithConditionCheck(require_head(table_, account)));
  const auto pk = account_key(account);
  request.AddTransactItems(WriteItem{}.WithConditionCheck(require_active_mfa(table_, pk)));
  request.AddTransactItems(WriteItem{}.WithPut(std::move(put)));
  return transact(client_, request, "TransactWriteItems add pairing", 2);
}

// -------------------------------------------------------------------------------------------------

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

  return PairingRecord{read_text(item.at("account")), expires,
                       read_number<std::uint32_t>(item, "failures")};
}

// -------------------------------------------------------------------------------------------------

auto epm::sync::DynamoStore::finish_pairing(std::string_view code_hash,
                                            const PairingRecord& pairing, const ExpectedMfa& mfa,
                                            const PairingUse& use, const DeviceRecord& device,
                                            std::int64_t now) -> bool
{
  const bool accepted = use.step || use.recovery;
  if (pairing.expires <= now)
  {
    return false;
  }
  if (accepted && !valid_second_factor(mfa, use, pairing, device))
  {
    return false;
  }

  const auto mfa_key = key(account_key(pairing.account), "mfa");
  const auto pair_key = key("pair#" + std::string(code_hash), "pair");
  Transaction request;
  request.AddTransactItems(WriteItem{}.WithConditionCheck(require_head(table_, pairing.account)));
  append_mfa_use(request, table_, mfa_key, mfa, use);
  append_pairing_use(request, table_, pair_key, pairing, accepted);

  if (accepted)
  {
    request.AddTransactItems(WriteItem{}.WithPut(new_device_put(table_, device)));
  }

  return transact(client_, request, "TransactWriteItems finish pairing", 3, true);
}
