module;

#include <cstdint>
#include <exception>
#include <limits>
#include <map>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

module epm.sync;

// -------------------------------------------------------------------------------------------------

namespace
{
  using epm::sync::DeviceRecord;
  using epm::sync::MfaRecord;
  using epm::sync::PairingRecord;
  using epm::sync::PairingUse;
  using DeviceKey = std::pair<std::string, std::string>;
  using DeviceIndex = std::map<DeviceKey, DeviceRecord>;
  using MfaSnapshot = std::optional<MfaRecord>;
  using PairingIndex = std::map<std::string, PairingRecord, std::less<>>;

  auto matches_mfa(const MfaRecord* current, const MfaSnapshot& expected) -> bool
  {
    if (!expected)
    {
      return current == nullptr;
    }

    return current && current->version == expected->version &&
           current->last_step == expected->last_step;
  }

  // -----------------------------------------------------------------------------------------------

  auto valid_pairing_factor(const MfaSnapshot& mfa, const PairingUse& use,
                            const PairingRecord& pairing, const DeviceRecord& device) -> bool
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

  auto insert_device(DeviceIndex& devices, const DeviceRecord& device) -> void
  {
    if (!devices.try_emplace({device.account, device.device}, device).second)
    {
      throw std::runtime_error("Device already exists");
    }
  }

  // -----------------------------------------------------------------------------------------------

  auto record_pairing_failure(PairingIndex& pairings, PairingIndex::iterator pairing) -> void
  {
    if (++pairing->second.failures >= epm::sync::max_pairing_failures)
    {
      pairings.erase(pairing);
    }
  }
}

// -------------------------------------------------------------------------------------------------

auto epm::sync::MemoryStore::add_invite(std::string_view invite_hash) -> void
{
  const std::lock_guard lock(mutex_);
  invites_.emplace(invite_hash);
}

// -------------------------------------------------------------------------------------------------

auto epm::sync::MemoryStore::create_account(std::string_view invite_hash,
                                           const DeviceRecord& device) -> bool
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
    insert_device(devices_, device);
  }
  catch (const std::exception&)
  {
    heads_.erase(head);
    throw;
  }

  invites_.erase(invite);
  return true;
}

// -------------------------------------------------------------------------------------------------

auto epm::sync::MemoryStore::delete_account(std::string_view account, std::string_view caller)
    -> void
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

// -------------------------------------------------------------------------------------------------

auto epm::sync::MemoryStore::add_device(const DeviceRecord& device) -> bool
{
  const std::lock_guard lock(mutex_);
  if (!heads_.contains(device.account))
  {
    return false;
  }
  insert_device(devices_, device);
  return true;
}

// -------------------------------------------------------------------------------------------------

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

// -------------------------------------------------------------------------------------------------

auto epm::sync::MemoryStore::save_device(const DeviceRecord& device, std::int64_t previous_time)
    -> bool
{
  const std::lock_guard lock(mutex_);
  const auto it = devices_.find({device.account, device.device});
  if (it == devices_.end() || it->second.last_time != previous_time ||
      device.last_time <= previous_time)
  {
    return false;
  }
  it->second = device;
  return true;
}

// -------------------------------------------------------------------------------------------------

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

// -------------------------------------------------------------------------------------------------

auto epm::sync::MemoryStore::remove_device(std::string_view account, std::string_view device)
    -> bool
{
  const std::lock_guard lock(mutex_);
  return devices_.erase({std::string(account), std::string(device)}) != 0;
}

// -------------------------------------------------------------------------------------------------

auto epm::sync::MemoryStore::load_revision(std::string_view account)
    -> std::optional<std::uint64_t>
{
  const std::lock_guard lock(mutex_);
  const auto it = heads_.find(account);
  if (it == heads_.end())
  {
    return std::nullopt;
  }
  return it->second;
}

// -------------------------------------------------------------------------------------------------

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

// -------------------------------------------------------------------------------------------------

auto epm::sync::MemoryStore::store_vault(std::string_view account, std::uint64_t base,
                                        std::string blob) -> std::optional<std::uint64_t>
{
  const std::lock_guard lock(mutex_);
  const auto head = heads_.find(account);
  const auto mfa = mfa_.find(account);
  constexpr auto max_revision = std::numeric_limits<std::uint64_t>::max();
  if (head == heads_.end() || head->second != base ||
      base == max_revision)
  {
    return std::nullopt;
  }

  if (mfa == mfa_.end() || !mfa->second.active)
  {
    return std::nullopt;
  }

  const auto revision = base + 1;
  vaults_.insert_or_assign(std::string(account), VaultRecord{revision, std::move(blob)});
  head->second = revision;
  return head->second;
}

// -------------------------------------------------------------------------------------------------

auto epm::sync::MemoryStore::load_mfa(std::string_view account) -> MfaSnapshot
{
  const std::lock_guard lock(mutex_);
  const auto it = mfa_.find(account);
  return it == mfa_.end() ? std::nullopt : std::optional{it->second};
}

// -------------------------------------------------------------------------------------------------

auto epm::sync::MemoryStore::save_mfa(std::string_view account, const MfaSnapshot& expected,
                                      const MfaRecord& next) -> bool
{
  const std::lock_guard lock(mutex_);
  const auto it = mfa_.find(account);
  const auto* current = it == mfa_.end() ? nullptr : &it->second;
  if (!heads_.contains(account))
  {
    return false;
  }
  if (!matches_mfa(current, expected))
  {
    return false;
  }

  if (next.version.empty() ||
      (expected && (next.version == expected->version || next.last_step < expected->last_step)))
  {
    return false;
  }
  mfa_.insert_or_assign(std::string(account), next);
  return true;
}

// -------------------------------------------------------------------------------------------------

auto epm::sync::MemoryStore::add_pairing(std::string_view code_hash, std::string_view account,
                                        std::int64_t expires) -> bool
{
  const std::lock_guard lock(mutex_);
  const auto mfa = mfa_.find(account);
  const bool account_exists = heads_.contains(account);
  if (!account_exists || mfa == mfa_.end() || !mfa->second.active)
  {
    return false;
  }

  if (!pairings_.try_emplace(std::string(code_hash),
                             PairingRecord{std::string(account), expires}).second)
  {
    throw std::runtime_error("Pairing code already exists");
  }
  return true;
}

// -------------------------------------------------------------------------------------------------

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

// -------------------------------------------------------------------------------------------------

auto epm::sync::MemoryStore::finish_pairing(std::string_view code_hash,
                                           const PairingRecord& pairing, const MfaSnapshot& mfa,
                                           const PairingUse& use, const DeviceRecord& device,
                                           std::int64_t now) -> bool
{
  const std::lock_guard lock(mutex_);
  const auto it = pairings_.find(code_hash);
  const auto current = mfa_.find(pairing.account);
  const auto* record = current == mfa_.end() ? nullptr : &current->second;
  const bool pairing_matches = it != pairings_.end() && it->second == pairing;
  if (!pairing_matches || pairing.expires <= now || !heads_.contains(pairing.account))
  {
    return false;
  }

  if (!matches_mfa(record, mfa))
  {
    return false;
  }

  if (!use.step && !use.recovery)
  {
    record_pairing_failure(pairings_, it);
    return true;
  }

  if (!valid_pairing_factor(mfa, use, pairing, device))
  {
    return false;
  }
  insert_device(devices_, device);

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
