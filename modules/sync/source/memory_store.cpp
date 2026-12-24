module;

#include <cstdint>
#include <exception>
#include <limits>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

module epm.sync;

// ---------------------------------------------------------------------------------------------------------------------

namespace
{
  auto matches_mfa(const epm::sync::MfaRecord* current, const std::optional<epm::sync::MfaRecord>& expected) -> bool
  {
    if (!expected)
    {
      return current == nullptr;
    }
    return current && current->version == expected->version && current->last_step == expected->last_step;
  }
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::sync::MemoryStore::add_invite(std::string_view invite_hash) -> void
{
  const std::lock_guard lock(mutex_);
  invites_.emplace(invite_hash);
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::sync::MemoryStore::create_account(std::string_view invite_hash, const DeviceRecord& device) -> bool
{
  const std::lock_guard lock(mutex_);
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
  const std::lock_guard lock(mutex_);
  const std::string id(account);
  const auto calling_device = std::pair{id, std::string(caller)};
  heads_.erase(id);
  vaults_.erase(id);
  mfa_.erase(id);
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
  const std::lock_guard lock(mutex_);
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
  const std::lock_guard lock(mutex_);
  const auto it = devices_.find({std::string(account), std::string(device)});
  if (it == devices_.end())
  {
    return std::nullopt;
  }
  return it->second;
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::sync::MemoryStore::save_device(const DeviceRecord& device, std::int64_t previous_time) -> bool
{
  const std::lock_guard lock(mutex_);
  const auto it = devices_.find({device.account, device.device});
  if (it == devices_.end() || it->second.last_time != previous_time || device.last_time <= previous_time)
  {
    return false;
  }
  it->second = device;
  return true;
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::sync::MemoryStore::list_devices(std::string_view account) -> std::vector<DeviceRecord>
{
  const std::lock_guard lock(mutex_);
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
  const std::lock_guard lock(mutex_);
  return devices_.erase({std::string(account), std::string(device)}) != 0;
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::sync::MemoryStore::load_revision(std::string_view account) -> std::optional<std::uint64_t>
{
  const std::lock_guard lock(mutex_);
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
  const std::lock_guard lock(mutex_);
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
  const std::lock_guard lock(mutex_);
  const auto head = heads_.find(account);
  const auto mfa = mfa_.find(account);
  if (head == heads_.end() || head->second != base || base == std::numeric_limits<std::uint64_t>::max() ||
      mfa == mfa_.end() || !mfa->second.active)
  {
    return std::nullopt;
  }
  vaults_.insert_or_assign(std::string(account), VaultRecord{base + 1, std::move(blob)});
  head->second = base + 1;
  return head->second;
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::sync::MemoryStore::load_mfa(std::string_view account) -> std::optional<MfaRecord>
{
  const std::lock_guard lock(mutex_);
  const auto it = mfa_.find(account);
  return it == mfa_.end() ? std::nullopt : std::optional{it->second};
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::sync::MemoryStore::save_mfa(std::string_view account, const std::optional<MfaRecord>& expected,
                                      const MfaRecord& next) -> bool
{
  const std::lock_guard lock(mutex_);
  const auto it = mfa_.find(account);
  const auto* current = it == mfa_.end() ? nullptr : &it->second;
  if (!heads_.contains(account) || !matches_mfa(current, expected) || next.version.empty() ||
      (expected && (next.version == expected->version || next.last_step < expected->last_step)))
  {
    return false;
  }
  mfa_.insert_or_assign(std::string(account), next);
  return true;
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::sync::MemoryStore::add_pairing(std::string_view code_hash, std::string_view account, std::int64_t expires)
    -> bool
{
  const std::lock_guard lock(mutex_);
  const auto mfa = mfa_.find(account);
  if (!heads_.contains(account) || mfa == mfa_.end() || !mfa->second.active)
  {
    return false;
  }
  if (!pairings_.try_emplace(std::string(code_hash), PairingRecord{std::string(account), expires}).second)
  {
    throw std::runtime_error("Pairing code already exists");
  }
  return true;
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::sync::MemoryStore::load_pairing(std::string_view code_hash, std::int64_t now)
    -> std::optional<PairingRecord>
{
  const std::lock_guard lock(mutex_);
  const auto it = pairings_.find(code_hash);
  if (it == pairings_.end() || it->second.expires <= now)
  {
    return std::nullopt;
  }
  return it->second;
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::sync::MemoryStore::finish_pairing(std::string_view code_hash, const PairingRecord& pairing,
                                            const std::optional<MfaRecord>& mfa, const PairingUse& use,
                                            const DeviceRecord& device, std::int64_t now) -> bool
{
  const std::lock_guard lock(mutex_);
  const auto it = pairings_.find(code_hash);
  const auto current = mfa_.find(pairing.account);
  const auto* record = current == mfa_.end() ? nullptr : &current->second;
  if (it == pairings_.end() || it->second != pairing || pairing.expires <= now || !heads_.contains(pairing.account) ||
      !matches_mfa(record, mfa))
  {
    return false;
  }
  if (!use.step && !use.recovery)
  {
    if (++it->second.failures >= max_pairing_failures)
    {
      pairings_.erase(it);
    }
    return true;
  }
  if (!mfa || !mfa->active || device.account != pairing.account ||
      (use.step && (*use.step <= mfa->last_step || use.recovery)) || (use.recovery && mfa->recovery_hash.empty()))
  {
    return false;
  }
  if (!devices_.try_emplace({device.account, device.device}, device).second)
  {
    throw std::runtime_error("Device already exists");
  }
  if (use.step)
  {
    current->second.last_step = *use.step;
  }
  else
  {
    mfa_.erase(current);
  }
  pairings_.erase(it);
  return true;
}
