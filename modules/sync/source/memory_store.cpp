module;

#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

module epm.sync;

// ---------------------------------------------------------------------------------------------------------------------

auto epm::sync::MemoryStore::count_new_account(std::int64_t day, std::uint32_t limit) -> bool
{
  if (limit == 0)
  {
    return false;
  }
  auto& count = new_accounts_[day];
  if (count >= limit)
  {
    return false;
  }
  ++count;
  return true;
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::sync::MemoryStore::add_device(const DeviceRecord& device) -> bool
{
  return devices_.try_emplace({device.account, device.device}, device).second;
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::sync::MemoryStore::find_device(std::string_view account, std::string_view device)
    -> std::optional<DeviceRecord>
{
  const auto it = devices_.find({std::string(account), std::string(device)});
  if (it == devices_.end())
  {
    return std::nullopt;
  }
  return it->second;
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::sync::MemoryStore::save_device(const DeviceRecord& device) -> void
{
  devices_.insert_or_assign({device.account, device.device}, device);
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::sync::MemoryStore::list_devices(std::string_view account) -> std::vector<DeviceRecord>
{
  std::vector<DeviceRecord> devices;
  for (auto it = devices_.lower_bound({std::string(account), {}}); it != devices_.end(); ++it)
  {
    if (it->first.first != account)
    {
      break;
    }
    devices.push_back(it->second);
  }
  return devices;
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::sync::MemoryStore::remove_device(std::string_view account, std::string_view device) -> bool
{
  return devices_.erase({std::string(account), std::string(device)}) != 0;
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::sync::MemoryStore::load_vault(std::string_view account) -> std::optional<VaultRecord>
{
  const auto it = vaults_.find(account);
  if (it == vaults_.end())
  {
    return std::nullopt;
  }
  return it->second;
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::sync::MemoryStore::store_vault(std::string_view account, std::uint64_t base, std::string blob)
    -> std::optional<std::uint64_t>
{
  const auto it = vaults_.find(account);
  const auto revision = it == vaults_.end() ? 0 : it->second.revision;
  if (base != revision || revision == std::numeric_limits<std::uint64_t>::max())
  {
    return std::nullopt;
  }
  vaults_.insert_or_assign(std::string(account), VaultRecord{revision + 1, std::move(blob)});
  return revision + 1;
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::sync::MemoryStore::add_pairing(std::string_view code_hash, std::string_view account, std::int64_t expires)
    -> void
{
  pairings_.insert_or_assign(std::string(code_hash), Pairing{std::string(account), expires});
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::sync::MemoryStore::take_pairing(std::string_view code_hash, std::int64_t now) -> std::optional<std::string>
{
  const auto it = pairings_.find(code_hash);
  if (it == pairings_.end())
  {
    return std::nullopt;
  }

  auto entry = pairings_.extract(it);
  if (entry.mapped().expires <= now)
  {
    return std::nullopt;
  }
  return std::move(entry.mapped().account);
}
