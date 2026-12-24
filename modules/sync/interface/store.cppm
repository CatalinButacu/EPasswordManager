module;

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

export module epm.sync:store;

export namespace epm::sync
{
  inline namespace v0
  {
    struct VaultRecord
    {
      std::uint64_t revision = 0;
      std::string blob;
    };

    struct DeviceRecord
    {
      std::string account;
      std::string device;
      std::array<std::byte, 32> public_key{};
      std::int64_t added = 0;
      std::int64_t last_time = 0;
      std::int64_t minute = 0;
      std::uint32_t count = 0;
    };

    class Store
    {
    public:
      virtual ~Store() = default;
      [[nodiscard]] virtual auto create_account(std::string_view invite_hash, const DeviceRecord& device) -> bool = 0;
      virtual auto delete_account(std::string_view account, std::string_view caller) -> void = 0;
      [[nodiscard]] virtual auto add_device(const DeviceRecord& device) -> bool = 0;
      [[nodiscard]] virtual auto find_device(std::string_view account, std::string_view device)
          -> std::optional<DeviceRecord> = 0;
      virtual auto save_device(const DeviceRecord& device) -> void = 0;
      [[nodiscard]] virtual auto list_devices(std::string_view account) -> std::vector<DeviceRecord> = 0;
      [[nodiscard]] virtual auto remove_device(std::string_view account, std::string_view device) -> bool = 0;
      [[nodiscard]] virtual auto load_revision(std::string_view account) -> std::optional<std::uint64_t> = 0;
      [[nodiscard]] virtual auto load_vault(std::string_view account) -> std::optional<VaultRecord> = 0;
      [[nodiscard]] virtual auto store_vault(std::string_view account, std::uint64_t base, std::string blob)
          -> std::optional<std::uint64_t> = 0;
      virtual auto add_pairing(std::string_view code_hash, std::string_view account, std::int64_t expires) -> void = 0;
      [[nodiscard]] virtual auto take_pairing(std::string_view code_hash, std::int64_t now)
          -> std::optional<std::string> = 0;
    };

    class MemoryStore final : public Store
    {
    public:
      auto add_invite(std::string_view invite_hash) -> void;
      [[nodiscard]] auto create_account(std::string_view invite_hash, const DeviceRecord& device) -> bool override;
      auto delete_account(std::string_view account, std::string_view caller) -> void override;
      [[nodiscard]] auto add_device(const DeviceRecord& device) -> bool override;
      [[nodiscard]] auto find_device(std::string_view account, std::string_view device)
          -> std::optional<DeviceRecord> override;
      auto save_device(const DeviceRecord& device) -> void override;
      [[nodiscard]] auto list_devices(std::string_view account) -> std::vector<DeviceRecord> override;
      [[nodiscard]] auto remove_device(std::string_view account, std::string_view device) -> bool override;
      [[nodiscard]] auto load_revision(std::string_view account) -> std::optional<std::uint64_t> override;
      [[nodiscard]] auto load_vault(std::string_view account) -> std::optional<VaultRecord> override;
      [[nodiscard]] auto store_vault(std::string_view account, std::uint64_t base, std::string blob)
          -> std::optional<std::uint64_t> override;
      auto add_pairing(std::string_view code_hash, std::string_view account, std::int64_t expires) -> void override;
      [[nodiscard]] auto take_pairing(std::string_view code_hash, std::int64_t now)
          -> std::optional<std::string> override;

    private:
      struct Pairing
      {
        std::string account;
        std::int64_t expires;
      };

      std::set<std::string, std::less<>> invites_;
      std::map<std::string, std::uint64_t, std::less<>> heads_;
      std::map<std::pair<std::string, std::string>, DeviceRecord> devices_;
      std::map<std::string, VaultRecord, std::less<>> vaults_;
      std::map<std::string, Pairing, std::less<>> pairings_;
    };
  }
}
