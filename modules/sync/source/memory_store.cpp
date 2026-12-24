module;

#include <cstdint>
#include <exception>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

module epm.sync;

// ---------------------------------------------------------------------------------------------------------------------

auto epm::sync::MemoryStore::add_invite(std::string_view invite_hash) -> void
{
  invites_.emplace(invite_hash);
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::sync::MemoryStore::create_account(std::string_view invite_hash, const DeviceRecord& device) -> bool
{
  const auto invite = invites_.find(invite_hash);
  if (invite == invites_.end())
  {
    return false;
  }
  const auto [head, inserted] = heads_.try_emplace(device.account, 0);
  if (!inserted)
  {
    throw std::runtime_error("Account already exists");
  }
  try
  {
    if (!devices_.try_emplace({device.account, device.device}, device).second)
    {
      throw std::runtime_error("Device already exists");
    }
  }
  catch (const std::exception&)
  {
    heads_.erase(head);
    throw;
  }
  invites_.erase(invite);
  return true;
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::sync::MemoryStore::delete_account(std::string_view account, std::string_view caller) -> void
{
  const std::string id(account);
  const auto calling_device = std::pair{id, std::string(caller)};
  heads_.erase(id);
  vaults_.erase(id);
  auto it = devices_.lower_bound({id, {}});
  while (it != devices_.end() && it->first.first == account)
  {
    if (it->first == calling_device)
    {
      ++it;
    }
    else
    {
      it = devices_.erase(it);
    }
  }
  devices_.erase(calling_device);
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::sync::MemoryStore::add_device(const DeviceRecord& device) -> bool
{
  if (!heads_.contains(device.account))
  {
    return false;
  }
  if (!devices_.try_emplace({device.account, device.device}, device).second)
  {
    throw std::runtime_error("Device already exists");
  }
  return true;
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
  devices_.at({device.account, device.device}) = device;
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

auto epm::sync::MemoryStore::load_revision(std::string_view account) -> std::optional<std::uint64_t>
{
  const auto it = heads_.find(account);
  if (it == heads_.end())
  {
    return std::nullopt;
  }
  return it->second;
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
  const auto head = heads_.find(account);
  if (head == heads_.end() || head->second != base || base == std::numeric_limits<std::uint64_t>::max())
  {
    return std::nullopt;
  }
  vaults_.insert_or_assign(std::string(account), VaultRecord{base + 1, std::move(blob)});
  head->second = base + 1;
  return head->second;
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
