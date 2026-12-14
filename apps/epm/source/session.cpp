#include <epm/app/session.hpp>

#include <QByteArray>
#include <QDir>
#include <QFileInfo>
#include <QList>
#include <QString>
#include <QVariantMap>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

import epm.crypto;
import epm.health;
import epm.vault;

using epm::app::EntryRow;
using epm::app::Session;
using epm::crypto::SecretText;

// ---------------------------------------------------------------------------------------------------------------------

struct Session::State
{
  std::optional<epm::vault::VaultFile> file;
};

// ---------------------------------------------------------------------------------------------------------------------

namespace
{
  auto to_secret(const QString& text) -> SecretText
  {
    QByteArray utf8 = text.toUtf8();
    SecretText secret(utf8.cbegin(), utf8.cend());
    epm::crypto::wipe(utf8.data(), static_cast<std::size_t>(utf8.size()));
    return secret;
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto to_qstring(const SecretText& text) -> QString
  {
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto to_qstring(const std::string& text) -> QString
  {
    return QString::fromStdString(text);
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto bytes_of(const SecretText& text) -> std::span<const std::byte>
  {
    return std::as_bytes(std::span{text});
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto message(std::errc code) -> QString
  {
    switch (code)
    {
      case std::errc::bad_message:
        return QStringLiteral("Wrong password or damaged vault file.");
      case std::errc::no_such_file_or_directory:
        return QStringLiteral("The vault file does not exist.");
      case std::errc::file_exists:
        return QStringLiteral("A vault file already exists.");
      default:
      {
        const std::string text = std::make_error_code(code).message();
        return QString::fromStdString(text);
      }
    }
  }
}

// ---------------------------------------------------------------------------------------------------------------------

Session::Session(QString vaultPath, std::uint32_t kdfPasses, std::uint32_t kdfMemoryKib, QObject* parent)
    : QObject{parent}, vaultPath_{std::move(vaultPath)}, kdfPasses_{kdfPasses}, kdfMemoryKib_{kdfMemoryKib},
      state_{std::make_unique<State>()}, entries_{new EntryModel{this}}
{
}

// ---------------------------------------------------------------------------------------------------------------------

Session::~Session() = default;

// ---------------------------------------------------------------------------------------------------------------------

auto Session::unlocked() const -> bool
{
  return state_->file.has_value();
}

// ---------------------------------------------------------------------------------------------------------------------

auto Session::vaultExists() const -> bool
{
  return QFileInfo::exists(vaultPath_);
}

// ---------------------------------------------------------------------------------------------------------------------

auto Session::error() const -> QString
{
  return error_;
}

// ---------------------------------------------------------------------------------------------------------------------

auto Session::entries() const -> epm::app::EntryModel*
{
  return entries_;
}

// ---------------------------------------------------------------------------------------------------------------------

auto Session::create(const QString& password, const QString& confirm) -> bool
{
  if (password != confirm)
  {
    setError(QStringLiteral("The two passwords differ."));
    return false;
  }
  if (password.size() < 8)
  {
    setError(QStringLiteral("Use at least 8 characters."));
    return false;
  }

  const QFileInfo info{vaultPath_};
  const QString folder = info.absolutePath();
  QDir{}.mkpath(folder);

  const SecretText secret = to_secret(password);
  const std::filesystem::path path = vaultPath_.toStdWString();
  const epm::crypto::KdfCost cost{kdfPasses_, kdfMemoryKib_};
  auto file = epm::vault::VaultFile::create(path, bytes_of(secret), cost);
  if (!file)
  {
    setError(message(file.error()));
    return false;
  }

  state_->file.emplace(std::move(*file));
  afterUnlock();
  return true;
}

// ---------------------------------------------------------------------------------------------------------------------

auto Session::open(const QString& password) -> bool
{
  const SecretText secret = to_secret(password);
  const std::filesystem::path path = vaultPath_.toStdWString();
  auto file = epm::vault::VaultFile::open(path, bytes_of(secret));
  if (!file)
  {
    setError(message(file.error()));
    return false;
  }

  state_->file.emplace(std::move(*file));
  afterUnlock();
  return true;
}

// ---------------------------------------------------------------------------------------------------------------------

auto Session::lock() -> void
{
  state_->file.reset();
  entries_->reset({});
  emit unlockedChanged();
}

// ---------------------------------------------------------------------------------------------------------------------

auto Session::entry(int row) const -> QVariantMap
{
  const int index = entries_->vaultIndex(row);
  if (!state_->file)
  {
    return {};
  }
  if (index < 0)
  {
    return {};
  }

  const auto all = state_->file->vault().entries();
  const epm::vault::Entry& stored = all[static_cast<std::size_t>(index)];
  QVariantMap map;
  map.insert(QStringLiteral("title"), to_qstring(stored.title));
  map.insert(QStringLiteral("username"), to_qstring(stored.username));
  map.insert(QStringLiteral("url"), to_qstring(stored.url));
  map.insert(QStringLiteral("password"), to_qstring(stored.password));
  map.insert(QStringLiteral("notes"), to_qstring(stored.notes));
  return map;
}

// ---------------------------------------------------------------------------------------------------------------------

auto Session::saveEntry(int row, const QString& title, const QString& username, const QString& url,
                        const QString& password, const QString& notes) -> bool
{
  if (!state_->file)
  {
    return false;
  }

  epm::vault::Entry entry;
  entry.title = title.toStdString();
  entry.username = username.toStdString();
  entry.url = url.toStdString();
  entry.password = to_secret(password);
  entry.notes = to_secret(notes);

  epm::vault::Vault& vault = state_->file->vault();
  if (row < 0)
  {
    const auto added = vault.add(std::move(entry));
    if (!added)
    {
      setError(message(added.error()));
      return false;
    }
    return saveAndRefresh();
  }

  const int index = entries_->vaultIndex(row);
  if (index < 0)
  {
    return false;
  }
  const auto all = vault.entries();
  entry.id = all[static_cast<std::size_t>(index)].id;
  const auto updated = vault.update(std::move(entry));
  if (!updated)
  {
    setError(message(updated.error()));
    return false;
  }
  return saveAndRefresh();
}

// ---------------------------------------------------------------------------------------------------------------------

auto Session::removeEntry(int row) -> bool
{
  const int index = entries_->vaultIndex(row);
  if (!state_->file)
  {
    return false;
  }
  if (index < 0)
  {
    return false;
  }

  epm::vault::Vault& vault = state_->file->vault();
  const auto all = vault.entries();
  const epm::vault::EntryId id = all[static_cast<std::size_t>(index)].id;
  const auto removed = vault.remove(id);
  if (!removed)
  {
    setError(message(removed.error()));
    return false;
  }
  return saveAndRefresh();
}

// ---------------------------------------------------------------------------------------------------------------------

auto Session::generatePassword() const -> QString
{
  const auto password = epm::health::generate_password();
  if (!password)
  {
    return {};
  }
  return to_qstring(*password);
}

// ---------------------------------------------------------------------------------------------------------------------

auto Session::setFilter(const QString& text) -> void
{
  filter_ = text;
  refresh();
}

// ---------------------------------------------------------------------------------------------------------------------

auto Session::setError(const QString& text) -> void
{
  if (error_ == text)
  {
    return;
  }
  error_ = text;
  emit errorChanged();
}

// ---------------------------------------------------------------------------------------------------------------------

auto Session::afterUnlock() -> void
{
  setError({});
  refresh();
  emit unlockedChanged();
  emit vaultExistsChanged();
}

// ---------------------------------------------------------------------------------------------------------------------

auto Session::saveAndRefresh() -> bool
{
  const auto saved = state_->file->save();
  if (!saved)
  {
    setError(message(saved.error()));
    return false;
  }
  setError({});
  refresh();
  return true;
}

// ---------------------------------------------------------------------------------------------------------------------

auto Session::refresh() -> void
{
  if (!state_->file)
  {
    entries_->reset({});
    return;
  }

  const epm::vault::Vault& vault = state_->file->vault();
  const auto all = vault.entries();
  const std::string filter = filter_.toStdString();
  QList<EntryRow> rows;
  for (const epm::vault::Entry* found : vault.search(filter))
  {
    const auto index = static_cast<int>(found - all.data());
    rows.append(EntryRow{to_qstring(found->title), to_qstring(found->username), to_qstring(found->url), index});
  }
  entries_->reset(std::move(rows));
}

// ---------------------------------------------------------------------------------------------------------------------
