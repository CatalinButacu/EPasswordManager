#include <epm/app/session.hpp>

#include <QByteArray>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QList>
#include <QString>
#include <QTemporaryFile>
#include <QVariantList>
#include <QVariantMap>
#include <algorithm>
#include <chrono>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <system_error>
#include <utility>
#include <vector>
#ifdef Q_OS_ANDROID
#include <QCoreApplication>
#include <QJniObject>
#else
#include <QClipboard>
#include <QCryptographicHash>
#include <QGuiApplication>
#include <QMimeData>
#endif

import epm.crypto;
import epm.health;
import epm.vault;

using epm::app::EntryRow;
using epm::app::Session;
using epm::crypto::SecretText;

// -------------------------------------------------------------------------------------------------

struct Session::State
{
  auto insertEntry(Session& session, epm::vault::Entry entry) -> bool;
  auto saveAndRefresh(Session& session, epm::vault::Vault next, bool localEdit = true) -> bool;
  [[nodiscard]] auto liveEntry(const QString& id) const -> const epm::vault::Entry*;

  std::optional<epm::vault::VaultFile> file;
};

// -------------------------------------------------------------------------------------------------

namespace
{
  using Bytes = std::span<const std::byte>;
  using VaultClock = std::filesystem::file_time_type::clock;

  auto to_secret(const QString& text) -> SecretText
  {
    QByteArray utf8 = text.toUtf8();
    SecretText secret(utf8.cbegin(), utf8.cend());
    epm::crypto::wipe(utf8.data(), static_cast<std::size_t>(utf8.size()));
    return secret;
  }

  // -----------------------------------------------------------------------------------------------

  auto to_qstring(const SecretText& text) -> QString
  {
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
  }

  // -----------------------------------------------------------------------------------------------

  auto to_qstring(const std::string& text) -> QString
  {
    return QString::fromStdString(text);
  }

  // -----------------------------------------------------------------------------------------------

  auto bytes_of(const SecretText& text) -> Bytes
  {
    return std::as_bytes(std::span{text});
  }

  // -----------------------------------------------------------------------------------------------

  auto bytes_of(QByteArrayView bytes) -> Bytes
  {
    return std::as_bytes(std::span{bytes.data(), static_cast<std::size_t>(bytes.size())});
  }

  // -----------------------------------------------------------------------------------------------

  auto to_byte_array(Bytes bytes) -> QByteArray
  {
    return {reinterpret_cast<const char*>(bytes.data()), static_cast<qsizetype>(bytes.size())};
  }

  // -----------------------------------------------------------------------------------------------

  auto id_text(const epm::vault::EntryId& id) -> QString
  {
    const auto bytes = to_byte_array(id);
    return QString::fromLatin1(bytes.toHex());
  }

  // -----------------------------------------------------------------------------------------------

  auto parse_id(const QString& text) -> std::optional<epm::vault::EntryId>
  {
    const auto hex = text.toLatin1();
    const auto bytes = QByteArray::fromHex(hex);
    epm::vault::EntryId id{};
    const auto size = static_cast<qsizetype>(id.size());
    const auto canonical = bytes.toHex();
    if (bytes.size() != size || canonical != hex)
    {
      return std::nullopt;
    }

    std::ranges::copy(bytes_of(bytes), id.begin());
    return id;
  }

  // -----------------------------------------------------------------------------------------------

  auto same_entry(const epm::vault::Entry& left, const epm::vault::Entry& right) -> bool
  {
    const auto encoded = epm::vault::encode(std::span{&left, 1});
    return encoded == epm::vault::encode(std::span{&right, 1});
  }

  // -----------------------------------------------------------------------------------------------

  auto same_vault(const epm::vault::Vault& left, const epm::vault::Vault& right) -> bool
  {
    const auto left_entries = left.entries();
    const auto right_entries = right.entries();
    const auto left_size = left_entries.size();
    if (left_size != right_entries.size())
    {
      return false;
    }

    for (const auto& entry : left_entries)
    {
      const auto* other = right.find(entry.id);
      if (!other || !same_entry(entry, *other))
      {
        return false;
      }
    }
    return true;
  }

  // -----------------------------------------------------------------------------------------------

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
        const auto error = std::make_error_code(code);
        return QString::fromStdString(error.message());
      }
    }
  }

  // -----------------------------------------------------------------------------------------------

  auto backup_message(std::errc code) -> QString
  {
    switch (code)
    {
      case std::errc::bad_message:
        return QStringLiteral("The password does not open the backup.");
      case std::errc::no_such_file_or_directory:
        return QStringLiteral("There is no backup.");
      default:
        return message(code);
    }
  }

  // -----------------------------------------------------------------------------------------------

  auto master_message(epm::health::MasterIssue issue) -> QString
  {
    switch (issue)
    {
      case epm::health::MasterIssue::too_short:
        return QStringLiteral("Use at least 12 characters.");
      case epm::health::MasterIssue::too_weak:
        return QStringLiteral("Use a longer password, or mix letters, digits and symbols.");
      case epm::health::MasterIssue::common:
        return QStringLiteral("This password is too common. Choose another one.");

      case epm::health::MasterIssue::none:
        return {};
    }
    return {};
  }

  // -----------------------------------------------------------------------------------------------

  auto issue_name(epm::health::Issue issue) -> QString
  {
    switch (issue)
    {
      case epm::health::Issue::weak:
        return QStringLiteral("weak");
      case epm::health::Issue::reused:
        return QStringLiteral("reused");
      case epm::health::Issue::old:
        return QStringLiteral("old");
    }
    return {};
  }

  // -----------------------------------------------------------------------------------------------

#ifndef Q_OS_ANDROID
  auto hash_of(const QString& text) -> QByteArray
  {
    const QByteArray utf8 = text.toUtf8();
    return QCryptographicHash::hash(utf8, QCryptographicHash::Sha256);
  }

  // -----------------------------------------------------------------------------------------------
#endif

  auto put_on_clipboard(const QString& text) -> void
  {
#ifdef Q_OS_ANDROID
    const auto context = QNativeInterface::QAndroidApplication::context();
    const auto value = QJniObject::fromString(text);
    QJniObject::callStaticMethod<void>("org/epasswordmanager/app/ClipboardClearer", "copySecret",
                                      "(Landroid/content/Context;Ljava/lang/String;)V",
                                      context.object<jobject>(), value.object<jstring>());
#else
    auto* data = new QMimeData;
    data->setText(text);

    const QByteArray zero(4, 0);
    data->setData(QStringLiteral("application/x-qt-windows-mime;"
                                "value=\"ExcludeClipboardContentFromMonitorProcessing\""), zero);
    data->setData(QStringLiteral("application/x-qt-windows-mime;"
                                "value=\"CanIncludeInClipboardHistory\""), zero);
    data->setData(QStringLiteral("application/x-qt-windows-mime;"
                                "value=\"CanUploadToCloudClipboard\""), zero);

    auto* clipboard = QGuiApplication::clipboard();
    clipboard->setMimeData(data);
#endif
  }

  // -----------------------------------------------------------------------------------------------

#ifndef Q_OS_ANDROID
  auto clear_copied_secret(QByteArray& copied_hash) -> void
  {
    auto* clipboard = QGuiApplication::clipboard();
    const auto current = hash_of(clipboard->text());
    if (current == copied_hash)
    {
      clipboard->clear();
    }
    copied_hash.clear();
  }

  // -----------------------------------------------------------------------------------------------
#endif

  auto save_joined_blob(QTemporaryFile& temporary, const QFileInfo& info, QByteArrayView blob)
      -> bool
  {
    if (!temporary.open())
    {
      return false;
    }
    const auto size = blob.size();
    const auto written = temporary.write(blob.data(), size);
    if (written != size || !temporary.flush())
    {
      return false;
    }
    return temporary.rename(info.absoluteFilePath());
  }
}

// -------------------------------------------------------------------------------------------------

Session::Session(QString vaultPath)
    : Session{std::move(vaultPath), epm::crypto::kdf_default.passes,
              epm::crypto::kdf_default.memory_kib}
{
}

// -------------------------------------------------------------------------------------------------

Session::Session(QString vaultPath, std::uint32_t kdfPasses, std::uint32_t kdfMemoryKib,
                 int autoLockMs, QObject* parent, [[maybe_unused]] int clipboardClearMs)
    : QObject{parent}, vaultPath_{std::move(vaultPath)}, kdfPasses_{kdfPasses},
      kdfMemoryKib_{kdfMemoryKib},
      state_{std::make_unique<State>()}, entries_{new EntryModel{this}}
{
  idleTimer_.setSingleShot(true);
  idleTimer_.setInterval(autoLockMs);
  connect(&idleTimer_, &QTimer::timeout, this, &Session::lock);

#ifndef Q_OS_ANDROID
  clipboardTimer_.setSingleShot(true);
  clipboardTimer_.setTimerType(Qt::PreciseTimer);
  clipboardTimer_.setInterval(clipboardClearMs);
  connect(&clipboardTimer_, &QTimer::timeout, this,
          [this]() -> void { clear_copied_secret(copiedHash_); });
#endif
}

// -------------------------------------------------------------------------------------------------

Session::~Session() = default;

// -------------------------------------------------------------------------------------------------

auto Session::unlocked() const -> bool
{
  return state_->file.has_value();
}

// -------------------------------------------------------------------------------------------------

auto Session::vaultExists() const -> bool
{
  return QFileInfo::exists(vaultPath_);
}

// -------------------------------------------------------------------------------------------------

auto Session::backupExists() const -> bool
{
  const auto path = epm::vault::backup_path(vaultPath_.toStdWString());
  return QFileInfo::exists(QString::fromStdWString(path.wstring()));
}

// -------------------------------------------------------------------------------------------------

auto Session::error() const -> QString
{
  return error_;
}

// -------------------------------------------------------------------------------------------------

auto Session::entries() const -> epm::app::EntryModel*
{
  return entries_;
}

// -------------------------------------------------------------------------------------------------

auto Session::create(const QString& password, const QString& confirm) -> bool
{
  if (password != confirm)
  {
    setError(QStringLiteral("The two passwords differ."));
    return false;
  }
  const SecretText secret = to_secret(password);
  const auto issue = epm::health::check_master(secret);
  if (issue != epm::health::MasterIssue::none)
  {
    setError(master_message(issue));
    return false;
  }

  const QFileInfo info{vaultPath_};
  const QString folder = info.absolutePath();
  QDir{}.mkpath(folder);

  const std::filesystem::path path = vaultPath_.toStdWString();
  const epm::crypto::KdfCost cost{kdfPasses_, kdfMemoryKib_, epm::crypto::kdf_default.lanes};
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

// -------------------------------------------------------------------------------------------------

auto Session::masterHint(const QString& password) const -> QString
{
  if (password.isEmpty())
  {
    return {};
  }
  return master_message(epm::health::check_master(to_secret(password)));
}

// -------------------------------------------------------------------------------------------------

auto Session::suggestPassphrase() const -> QString
{
  const auto phrase = epm::health::generate_passphrase();
  if (!phrase)
  {
    return {};
  }
  return to_qstring(*phrase);
}

// -------------------------------------------------------------------------------------------------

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

// -------------------------------------------------------------------------------------------------

auto Session::backupInfo(const QString& password) -> QVariantMap
{
  setError({});
  const SecretText secret = to_secret(password);

  const auto info = epm::vault::inspect_backup(vaultPath_.toStdWString(), bytes_of(secret));
  if (!info)
  {
    setError(backup_message(info.error()));
    return {};
  }

  using std::chrono::duration_cast;
  using std::chrono::milliseconds;
  const auto age = duration_cast<milliseconds>(info->saved - VaultClock::now());
  const auto now = std::chrono::system_clock::now();
  const auto millis = duration_cast<milliseconds>(now.time_since_epoch()) + age;
  const auto saved = QDateTime::fromMSecsSinceEpoch(millis.count());
  return {{QStringLiteral("entries"), static_cast<int>(info->entries)},
          {QStringLiteral("saved"), saved.toString(QStringLiteral("yyyy-MM-dd HH:mm"))}};
}

// -------------------------------------------------------------------------------------------------

auto Session::restoreBackup(const QString& password) -> bool
{
  setError({});
  const SecretText secret = to_secret(password);

  const auto now = QDateTime::currentDateTime();
  const auto formatted = now.toString(QStringLiteral("yyyyMMdd-HHmmss"));
  const auto stamp = formatted.toStdString();
  const auto path = vaultPath_.toStdWString();
  const auto restored = epm::vault::restore_backup(path, bytes_of(secret), stamp);
  if (!restored)
  {
    setError(backup_message(restored.error()));
    return false;
  }

  const bool opened = open(password);
  if (!opened)
  {
    lock();
    emit vaultExistsChanged();
  }
  return opened;
}

// -------------------------------------------------------------------------------------------------

auto Session::lock() -> void
{
  if (!state_->file)
  {
    return;
  }
  idleTimer_.stop();
  state_->file.reset();
  entries_->reset({});
  emit unlockedChanged();
}

// -------------------------------------------------------------------------------------------------

auto Session::State::liveEntry(const QString& text) const -> const epm::vault::Entry*
{
  if (!file)
  {
    return nullptr;
  }
  const auto id = parse_id(text);
  const auto& vault = file->vault();
  const auto* stored = id ? vault.find(*id) : nullptr;
  return stored && !stored->deleted ? stored : nullptr;
}

// -------------------------------------------------------------------------------------------------

auto Session::entry(const QString& id) const -> QVariantMap
{
  const auto* stored = state_->liveEntry(id);
  if (!stored)
  {
    return {};
  }

  QVariantMap map;
  map.insert(QStringLiteral("id"), id);
  map.insert(QStringLiteral("title"), to_qstring(stored->title));
  map.insert(QStringLiteral("username"), to_qstring(stored->username));
  map.insert(QStringLiteral("url"), to_qstring(stored->url));
  map.insert(QStringLiteral("password"), to_qstring(stored->password));
  map.insert(QStringLiteral("notes"), to_qstring(stored->notes));
  return map;
}

// -------------------------------------------------------------------------------------------------

auto Session::saveEntry(const QString& id, const QString& title, const QString& username,
                        const QString& url, const QString& password, const QString& notes) -> bool
{
  if (!state_->file)
  {
    setError(tr("Unlock the vault to save an entry."));
    return false;
  }

  const bool creating = id.isEmpty();
  const auto* stored = creating ? nullptr : state_->liveEntry(id);
  if (!creating && !stored)
  {
    setError(tr("This entry no longer exists. Your changes were not saved."));
    return false;
  }

  epm::vault::Entry entry;
  entry.title = title.toStdString();
  entry.username = username.toStdString();
  entry.url = url.toStdString();
  entry.password = to_secret(password);
  entry.notes = to_secret(notes);

  if (creating)
  {
    return state_->insertEntry(*this, std::move(entry));
  }

  entry.id = stored->id;
  epm::vault::Vault next = state_->file->vault();
  const auto saved = next.update(std::move(entry));
  if (!saved)
  {
    setError(message(saved.error()));
    return false;
  }
  return state_->saveAndRefresh(*this, std::move(next));
}

// -------------------------------------------------------------------------------------------------

auto Session::State::insertEntry(Session& session, epm::vault::Entry entry) -> bool
{
  epm::vault::Vault next = file->vault();
  const auto added = next.add(std::move(entry));
  if (!added)
  {
    session.setError(message(added.error()));
    return false;
  }
  return saveAndRefresh(session, std::move(next));
}

// -------------------------------------------------------------------------------------------------

auto Session::removeEntry(const QString& id) -> bool
{
  if (!state_->file)
  {
    setError(tr("Unlock the vault to delete an entry."));
    return false;
  }
  const auto* stored = state_->liveEntry(id);
  if (!stored)
  {
    setError(tr("This entry no longer exists."));
    return false;
  }

  epm::vault::Vault next = state_->file->vault();
  const auto removed = next.remove(stored->id);
  if (!removed)
  {
    setError(message(removed.error()));
    return false;
  }
  return state_->saveAndRefresh(*this, std::move(next));
}

// -------------------------------------------------------------------------------------------------

auto Session::generatePassword() const -> QString
{
  const auto password = epm::health::generate_password();
  if (!password)
  {
    return {};
  }
  return to_qstring(*password);
}

// -------------------------------------------------------------------------------------------------

auto Session::setFilter(const QString& text) -> void
{
  filter_ = text;
  refresh();
}

// -------------------------------------------------------------------------------------------------

auto Session::setError(const QString& text) -> void
{
  if (error_ == text)
  {
    return;
  }
  error_ = text;
  emit errorChanged();
}

// -------------------------------------------------------------------------------------------------

auto Session::afterUnlock() -> void
{
  setError({});
  idleTimer_.start();
  refresh();
  emit unlockedChanged();
  emit vaultExistsChanged();
}

// -------------------------------------------------------------------------------------------------

auto Session::State::saveAndRefresh(Session& session, epm::vault::Vault next, bool localEdit)
    -> bool
{
  const bool hadBackup = session.backupExists();
  const auto saved = file->save(std::move(next));
  if (!saved)
  {
    session.setError(message(saved.error()));
    return false;
  }

  session.setError({});
  session.refresh();
  if (hadBackup != session.backupExists())
  {
    emit session.vaultExistsChanged();
  }
  if (localEdit)
  {
    emit session.vaultSaved();
  }
  return true;
}

// -------------------------------------------------------------------------------------------------

auto Session::refresh() -> void
{
  if (!state_->file)
  {
    entries_->reset({});
    return;
  }

  const epm::vault::Vault& vault = state_->file->vault();
  const std::string filter = filter_.toStdString();
  QList<EntryRow> rows;
  for (const epm::vault::Entry* found : vault.search(filter))
  {
    rows.append(EntryRow{to_qstring(found->title), to_qstring(found->username),
                         to_qstring(found->url), id_text(found->id)});
  }

  entries_->reset(std::move(rows));
}

// -------------------------------------------------------------------------------------------------

auto Session::syncFingerprint() const -> QByteArray
{
  const auto& vault = state_->file->vault();
  return to_byte_array(epm::crypto::sha256(epm::vault::encode(vault.entries())));
}

// -------------------------------------------------------------------------------------------------

auto Session::syncSnapshot(QByteArrayView remote, bool forceUpload)
    -> std::expected<SyncSnapshot, QString>
{
  if (!state_->file)
  {
    return std::unexpected(tr("Unlock the vault to sync."));
  }
  auto& file = *state_->file;
  std::optional<epm::vault::MergeResult> merged;
  bool matchesRemote = false;

  if (!remote.isEmpty())
  {
    const auto decoded = file.decrypt_blob(bytes_of(remote));
    if (!decoded)
    {
      return std::unexpected(tr("The remote vault could not be opened with this vault's key."));
    }
    merged = epm::vault::merge(file.vault(), *decoded);
    matchesRemote = same_vault(merged->vault, *decoded);
  }

  const auto& next = merged ? merged->vault : file.vault();
  const auto fingerprint = epm::crypto::sha256(epm::vault::encode(next.entries()));
  SyncSnapshot snapshot{to_byte_array(fingerprint), {}, matchesRemote};

  if (!matchesRemote || forceUpload)
  {
    const auto blob = file.encrypted_blob(next);
    if (!blob)
    {
      return std::unexpected(message(blob.error()));
    }
    snapshot.blob = to_byte_array(*blob);
  }

  const bool changed = merged && merged->from_remote != 0;
  if (changed && !state_->saveAndRefresh(*this, std::move(merged->vault), false))
  {
    return std::unexpected(error());
  }
  return snapshot;
}

// -------------------------------------------------------------------------------------------------

auto Session::protectSyncState(QByteArrayView bytes, bool decrypt) const
    -> std::expected<QByteArray, QString>
{
  if (!state_->file)
  {
    return std::unexpected(tr("Unlock the vault to access sync state."));
  }
  const auto key = state_->file->derive_subkey(std::span<const char, 8>{"EPMSYNC1", 8});
  if (!key)
  {
    return std::unexpected(message(key.error()));
  }

  const auto data = bytes_of(bytes);
  if (decrypt)
  {
    const auto plain = epm::crypto::open(key->bytes(), data, {});
    if (!plain)
    {
      return std::unexpected(message(plain.error()));
    }
    return to_byte_array(plain->bytes());
  }

  const auto sealed = epm::crypto::seal(key->bytes(), data, {});
  if (!sealed)
  {
    return std::unexpected(message(sealed.error()));
  }
  return to_byte_array(*sealed);
}

// -------------------------------------------------------------------------------------------------

auto Session::installJoinedVault(QByteArrayView blob, const QString& password)
    -> std::optional<QByteArray>
{
  const auto already_unlocked = unlocked();
  if (already_unlocked || vaultExists())
  {
    setError(tr("A vault already exists."));
    return std::nullopt;
  }
  const SecretText secret = to_secret(password);
  auto file =
      epm::vault::VaultFile::open_blob(vaultPath_.toStdWString(), bytes_of(secret), bytes_of(blob));

  if (!file)
  {
    setError(message(file.error()));
    return std::nullopt;
  }

  const auto& vault = file->vault();
  const auto encoded = epm::vault::encode(vault.entries());
  auto fingerprint = to_byte_array(epm::crypto::sha256(encoded));
  const QFileInfo info{vaultPath_};
  if (!QDir{}.mkpath(info.absolutePath()))
  {
    setError(tr("The vault folder could not be created."));
    return std::nullopt;
  }

  QTemporaryFile temporary{info.absoluteFilePath() + QStringLiteral(".join-XXXXXX")};
  if (!save_joined_blob(temporary, info, blob))
  {
    setError(tr("The downloaded vault could not be saved."));
    return std::nullopt;
  }
  temporary.setAutoRemove(false);
  state_->file.emplace(std::move(*file));
  return fingerprint;
}

// -------------------------------------------------------------------------------------------------

auto Session::rollbackJoinedVault() -> bool
{
  state_->file.reset();
  if (!QFile::remove(vaultPath_))
  {
    emit vaultExistsChanged();
    return false;
  }
  return true;
}

// -------------------------------------------------------------------------------------------------

auto Session::report() const -> QVariantList
{
  if (!state_->file)
  {
    return {};
  }

  const auto& vault = state_->file->vault();
  const auto all = vault.entries();
  const auto now = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
  QVariantList rows;

  for (const epm::health::Finding& finding : epm::health::check(all, now))
  {
    const auto same_id = [&finding](const epm::vault::Entry& entry) -> bool
    { return entry.id == finding.id; };
    const auto found = std::ranges::find_if(all, same_id);
    if (found == all.end())
    {
      continue;
    }

    QVariantMap row;
    row.insert(QStringLiteral("title"), to_qstring(found->title));
    row.insert(QStringLiteral("issue"), issue_name(finding.issue));
    rows.append(row);
  }
  return rows;
}

// -------------------------------------------------------------------------------------------------

auto Session::copySecret(const QString& text) -> void
{
  put_on_clipboard(text);
#ifndef Q_OS_ANDROID
  copiedHash_ = hash_of(text);
  clipboardTimer_.start();
#endif
}

// -------------------------------------------------------------------------------------------------

auto Session::copyPassword(const QString& id) -> bool
{
  const auto* stored = state_->liveEntry(id);
  if (!stored)
  {
    setError(tr("This entry is no longer available."));
    return false;
  }
  copySecret(to_qstring(stored->password));
  return true;
}

// -------------------------------------------------------------------------------------------------

auto Session::touch() -> void
{
  if (unlocked())
  {
    idleTimer_.start();
  }
}

// -------------------------------------------------------------------------------------------------

auto Session::candidates(const QString& windowTitle, const QString& search) const -> QVariantList
{
  if (!state_->file)
  {
    return {};
  }

  const epm::vault::Vault& vault = state_->file->vault();
  const auto all = vault.entries();
  std::vector<const epm::vault::Entry*> found;

  if (search.isEmpty())
  {
    const std::string title = windowTitle.toStdString();
    found = epm::vault::match_window(all, title);
  }
  else
  {
    const std::string text = search.toStdString();
    found = vault.search(text);
  }

  QVariantList rows;
  for (const epm::vault::Entry* stored : found)
  {
    QVariantMap row;
    row.insert(QStringLiteral("index"), static_cast<int>(stored - all.data()));
    row.insert(QStringLiteral("title"), to_qstring(stored->title));
    row.insert(QStringLiteral("username"), to_qstring(stored->username));

    rows.append(row);
  }
  return rows;
}

// -------------------------------------------------------------------------------------------------

auto Session::credentials(int vaultIndex) const -> std::optional<std::pair<QString, QString>>
{
  if (!state_->file)
  {
    return std::nullopt;
  }
  if (vaultIndex < 0)
  {
    return std::nullopt;
  }

  const auto& vault = state_->file->vault();
  const auto all = vault.entries();
  const auto index = static_cast<std::size_t>(vaultIndex);
  if (index >= all.size())
  {
    return std::nullopt;
  }

  const epm::vault::Entry& stored = all[index];
  if (stored.deleted)
  {
    return std::nullopt;
  }
  return std::pair{to_qstring(stored.username), to_qstring(stored.password)};
}

// -------------------------------------------------------------------------------------------------
