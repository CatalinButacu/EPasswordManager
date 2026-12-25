#ifndef EPM_SYNC_SERVER_DYNAMO_STORE_HPP
#define EPM_SYNC_SERVER_DYNAMO_STORE_HPP

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <aws/dynamodb/DynamoDBClient.h>
#include <aws/dynamodb/model/CancellationReason.h>

import epm.sync;

namespace epm::sync
{
  [[nodiscard]] auto is_dynamo_throttling(
      Aws::DynamoDB::DynamoDBErrors error,
      std::span<const Aws::DynamoDB::Model::CancellationReason> reasons = {}) -> bool;

  class DynamoStore final : public Store
  {
  public:
    DynamoStore();
    explicit DynamoStore(std::string_view table);

    [[nodiscard]] static auto client_configuration() -> Aws::DynamoDB::DynamoDBClientConfiguration;

    [[nodiscard]] auto create_account(std::string_view invite_hash, const DeviceRecord& device)
        -> bool override;
    auto delete_account(std::string_view account, std::string_view caller) -> void override;
    [[nodiscard]] auto add_device(const DeviceRecord& device) -> bool override;
    [[nodiscard]] auto find_device(std::string_view account, std::string_view device)
        -> std::optional<DeviceRecord> override;
    [[nodiscard]] auto save_device(const DeviceRecord& device, std::int64_t previous_time)
        -> bool override;
    [[nodiscard]] auto list_devices(std::string_view account) -> std::vector<DeviceRecord> override;
    [[nodiscard]] auto remove_device(std::string_view account, std::string_view device)
        -> bool override;
    [[nodiscard]] auto load_revision(std::string_view account)
        -> std::optional<std::uint64_t> override;
    [[nodiscard]] auto load_vault(std::string_view account) -> std::optional<VaultRecord> override;
    [[nodiscard]] auto store_vault(std::string_view account, std::uint64_t base, std::string blob)
        -> std::optional<std::uint64_t> override;
    [[nodiscard]] auto load_mfa(std::string_view account) -> std::optional<MfaRecord> override;
    [[nodiscard]] auto save_mfa(std::string_view account, const std::optional<MfaRecord>& expected,
                                const MfaRecord& next) -> bool override;
    [[nodiscard]] auto add_pairing(std::string_view code_hash, std::string_view account,
                                  std::int64_t expires) -> bool override;
    [[nodiscard]] auto load_pairing(std::string_view code_hash, std::int64_t now)
        -> std::optional<PairingRecord> override;
    [[nodiscard]] auto finish_pairing(std::string_view code_hash, const PairingRecord& pairing,
                                      const std::optional<MfaRecord>& mfa, const PairingUse& use,
                                      const DeviceRecord& device, std::int64_t now)
        -> bool override;

  private:
    Aws::String table_;
    Aws::DynamoDB::DynamoDBClient client_;
  };
}

#endif
