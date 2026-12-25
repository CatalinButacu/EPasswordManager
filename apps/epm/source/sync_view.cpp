#include <epm/app/sync_view.hpp>

#include <epm/app/session.hpp>

#include <QJsonArray>
#include <QPointer>
#include <QVariantMap>
#include <algorithm>
#include <qrcodegen.hpp>
#include <utility>

using epm::app::SyncClient;
using epm::app::SyncView;

namespace
{
  auto factor(bool isRecovery) -> SyncClient::Factor
  {
    return isRecovery ? SyncClient::Factor::Recovery : SyncClient::Factor::Totp;
  }

  // -----------------------------------------------------------------------------------------------

  auto validSecret(const QString& secret) -> bool
  {
    const auto base32 = [](QChar ch) -> bool
    {
      const auto letter = ch.unicode();
      return (letter >= 'A' && letter <= 'Z') || (letter >= '2' && letter <= '7');
    };
    const auto size = secret.size();
    return size == 32 && std::ranges::all_of(secret, base32);
  }

  // -----------------------------------------------------------------------------------------------

  auto makeQr(const QString& uri) -> QStringList
  {
    const auto text = uri.toLatin1();
    const auto qr = qrcodegen::QrCode::encodeText(text.constData(), qrcodegen::QrCode::Ecc::MEDIUM);
    const auto size = qr.getSize();
    QStringList modules;
    modules.reserve(size);

    for (int y = 0; y < size; ++y)
    {
      QString row;
      row.reserve(size);
      for (int x = 0; x < size; ++x)
      {
        row.append(QLatin1Char(qr.getModule(x, y) ? '1' : '0'));
      }

      modules.append(std::move(row));
    }
    return modules;
  }
}

// -------------------------------------------------------------------------------------------------

SyncView::SyncView(SyncClient& client, Session& session) : client_{client}, session_{session}
{
  connect(&client_, &SyncClient::changed, this, &SyncView::onClientChanged);
  connect(&session_, &Session::unlockedChanged, this, &SyncView::onSessionChanged);
}

// -------------------------------------------------------------------------------------------------

auto SyncView::available() const -> bool
{
  return client_.available();
}

// -------------------------------------------------------------------------------------------------

auto SyncView::configured() const -> bool
{
  return client_.configured();
}

// -------------------------------------------------------------------------------------------------

auto SyncView::busy() const -> bool
{
  return client_.busy();
}

// -------------------------------------------------------------------------------------------------

auto SyncView::mfaRequired() const -> bool
{
  return recoveryJoin_ || client_.mfaRequired();
}

// -------------------------------------------------------------------------------------------------

auto SyncView::mfaPending() const -> bool
{
  return pendingSetup_ != Action::Other;
}

// -------------------------------------------------------------------------------------------------

auto SyncView::mfaReplacing() const -> bool
{
  return pendingSetup_ == Action::ReplaceTotp || pendingSetup_ == Action::ReplaceRecovery;
}

// -------------------------------------------------------------------------------------------------

auto SyncView::hasRemoteVault() const -> bool
{
  return client_.hasRemoteVault();
}

// -------------------------------------------------------------------------------------------------

auto SyncView::synced() const -> bool
{
  return client_.synced();
}

// -------------------------------------------------------------------------------------------------

auto SyncView::pendingJoin() const -> bool
{
  return client_.pendingJoin();
}

// -------------------------------------------------------------------------------------------------

auto SyncView::joinReady() const -> bool
{
  return client_.joinReady();
}

// -------------------------------------------------------------------------------------------------

auto SyncView::error() const -> QString
{
  const bool useClientError = error_.isEmpty();
  return useClientError ? client_.error() : error_;
}

// -------------------------------------------------------------------------------------------------

auto SyncView::mfaSecret() const -> QString
{
  return mfaSecret_;
}

// -------------------------------------------------------------------------------------------------

auto SyncView::otpauthUri() const -> QString
{
  return otpauthUri_;
}

// -------------------------------------------------------------------------------------------------

auto SyncView::qrModules() const -> QStringList
{
  return qrModules_;
}

// -------------------------------------------------------------------------------------------------

auto SyncView::recoveryCode() const -> QString
{
  return recoveryCode_;
}

// -------------------------------------------------------------------------------------------------

auto SyncView::pairingCodeText() const -> QString
{
  return pairingCodeText_;
}

// -------------------------------------------------------------------------------------------------

auto SyncView::pairingExpires() const -> qint64
{
  return pairingExpires_;
}

// -------------------------------------------------------------------------------------------------

auto SyncView::devices() const -> QVariantList
{
  return devices_;
}

// -------------------------------------------------------------------------------------------------

auto SyncView::createAccount(const QString& invite) -> void
{
  client_.createAccount(invite, completion(Action::Create));
}

// -------------------------------------------------------------------------------------------------

auto SyncView::beginMfa() -> void
{
  client_.beginMfa(completion(Action::Begin));
}

// -------------------------------------------------------------------------------------------------

auto SyncView::replaceMfa(const QString& code, bool isRecovery) -> void
{
  const auto action = isRecovery ? Action::ReplaceRecovery : Action::ReplaceTotp;
  client_.beginMfa(factor(isRecovery), code, completion(action));
}

// -------------------------------------------------------------------------------------------------

auto SyncView::confirmMfa(const QString& code) -> void
{
  client_.confirmMfa(code, completion(Action::Confirm));
}

// -------------------------------------------------------------------------------------------------

auto SyncView::pairingCode() -> void
{
  client_.pairingCode(completion(Action::Pair));
}

// -------------------------------------------------------------------------------------------------

auto SyncView::join(const QString& pairingCode, const QString& code, bool isRecovery) -> void
{
  const auto action = isRecovery ? Action::JoinRecovery : Action::JoinTotp;
  client_.join(pairingCode, factor(isRecovery), code, completion(action));
}

// -------------------------------------------------------------------------------------------------

auto SyncView::retryDownload() -> void
{
  client_.resumeJoin(completion(Action::Other));
}

// -------------------------------------------------------------------------------------------------

auto SyncView::unlockJoined(const QString& password) -> bool
{
  error_.clear();
  return client_.unlockJoinedVault(password);
}

// -------------------------------------------------------------------------------------------------

auto SyncView::syncNow() -> void
{
  client_.syncNow(completion(Action::Sync));
}

// -------------------------------------------------------------------------------------------------

auto SyncView::refreshDevices() -> void
{
  client_.listDevices(completion(Action::Devices));
}

// -------------------------------------------------------------------------------------------------

auto SyncView::removeDevice(const QString& id) -> void
{
  client_.removeDevice(id, completion(Action::Remove));
}

// -------------------------------------------------------------------------------------------------

auto SyncView::turnOff() -> bool
{
  error_.clear();
  ++generation_;
  if (!client_.turnOff())
  {
    return false;
  }
  clearSecrets();
  return true;
}

// -------------------------------------------------------------------------------------------------

auto SyncView::deleteAccount() -> void
{
  client_.deleteAccount(completion(Action::Delete));
}

// -------------------------------------------------------------------------------------------------

auto SyncView::copyText(const QString& text) -> void
{
  session_.copySecret(text);
}

// -------------------------------------------------------------------------------------------------

auto SyncView::clearSecrets() -> void
{
  ++generation_;
  clearSetup();
  recoveryCode_.clear();
  pairingCodeText_.clear();
  pairingExpires_ = 0;
  devices_.clear();

  emit changed();
}

// -------------------------------------------------------------------------------------------------

auto SyncView::clearSetup() -> void
{
  mfaSecret_.clear();
  otpauthUri_.clear();
  qrModules_.clear();
}

// -------------------------------------------------------------------------------------------------

auto SyncView::completion(Action action) -> SyncClient::Done
{
  error_.clear();
  return [self = QPointer<SyncView>{this}, generation = generation_, action](
             const SyncClient::Result& result) -> void
  {
    if (self)
    {
      self->complete(action, generation, result);
    }
  };
}

// -------------------------------------------------------------------------------------------------

auto SyncView::complete(Action action, quint64 generation, const SyncClient::Result& result) -> void
{
  trackSetup(action, result);
  if (generation_ == generation)
  {
    finish(action, result);
  }
  else
  {
    emit changed();
  }
}

// -------------------------------------------------------------------------------------------------

auto SyncView::onClientChanged() -> void
{
  const bool configured = client_.configured();
  if (!configured && !client_.pendingJoin())
  {
    pendingSetup_ = Action::Other;
    recoveryJoin_ = false;
  }
  emit changed();
}

// -------------------------------------------------------------------------------------------------

auto SyncView::onSessionChanged() -> void
{
  if (!session_.unlocked())
  {
    clearSecrets();
  }
}

// -------------------------------------------------------------------------------------------------

auto SyncView::trackSetup(Action action, const SyncClient::Result& result) -> void
{
  if (action == Action::JoinRecovery && client_.pendingJoin())
  {
    recoveryJoin_ = true;
  }
  if (!result.error.isEmpty())
  {
    return;
  }

  switch (action)
  {
    case Action::Begin:
    case Action::ReplaceTotp:
    case Action::ReplaceRecovery:
      pendingSetup_ = action;
      break;

    case Action::Confirm:
      pendingSetup_ = Action::Other;
      recoveryJoin_ = false;
      break;
    default:
      break;
  }
}

// -------------------------------------------------------------------------------------------------

auto SyncView::finish(Action action, const SyncClient::Result& result) -> void
{
  error_ = actionError(action, result);
  if (!result.error.isEmpty())
  {
    emit changed();
    return;
  }

  if (action == Action::Remove)
  {
    if (client_.configured())
    {
      devices_.clear();
      refreshDevices();
      return;
    }
    clearSecrets();
    return;
  }

  if (action == Action::Delete)
  {
    clearSecrets();
    return;
  }
  showResult(action, result.data);
  emit changed();
}

// -------------------------------------------------------------------------------------------------

auto SyncView::showResult(Action action, const QJsonValue& data) -> void
{
  switch (action)
  {
    case Action::Begin:
    case Action::ReplaceTotp:
    case Action::ReplaceRecovery:
      showSetup(data);
      break;

    case Action::Confirm:
      recoveryCode_ = data[QStringLiteral("recovery")].toString();
      clearSetup();
      break;
    case Action::Pair:
      showPairing(data);
      break;

    case Action::Devices:
      showDevices(data);
      break;

    default:
      break;
  }
}

// -------------------------------------------------------------------------------------------------

auto SyncView::actionError(Action action, const SyncClient::Result& result) -> QString
{
  const auto reason = result.data[QStringLiteral("error")].toString();
  if (action == Action::Create && result.status == 403 && reason == QStringLiteral("invite"))
  {
    return tr("The invite code is invalid or has already been used.");
  }
  const bool joining = action == Action::JoinTotp || action == Action::JoinRecovery;
  if (joining && result.status == 401 && reason == QStringLiteral("pairing"))
  {
    return tr("The pairing code is invalid or has expired.");
  }

  if (reason != QStringLiteral("mfa") || (result.status != 401 && result.status != 403))
  {
    return result.error;
  }

  switch (action)
  {
    case Action::Begin:
      return tr("An authenticator is already set up. Use a current code or the recovery code "
                "to replace it.");
    case Action::Confirm:
      return tr("The authenticator code was rejected or setup is no longer pending.");

    case Action::ReplaceTotp:
    case Action::JoinTotp:
      return tr("The authenticator code was rejected.");

    case Action::ReplaceRecovery:
    case Action::JoinRecovery:
      return tr("The recovery code was rejected.");
    case Action::Pair:
      return tr("Set up an authenticator before requesting a pairing code.");
    case Action::Sync:
      return tr("Set up an authenticator before uploading the vault.");

    default:
      return result.error;
  }
}

// -------------------------------------------------------------------------------------------------

auto SyncView::showSetup(const QJsonValue& data) -> void
{
  const auto secret = data[QStringLiteral("secret")].toString();
  if (!validSecret(secret))
  {
    error_ = tr("The server returned an invalid authenticator secret.");
    return;
  }
  mfaSecret_ = secret;
  otpauthUri_ = QStringLiteral("otpauth://totp/EPasswordManager?secret=%1&issuer=EPasswordManager")
                    .arg(secret);
  qrModules_ = makeQr(otpauthUri_);
}

// -------------------------------------------------------------------------------------------------

auto SyncView::showPairing(const QJsonValue& data) -> void
{
  const auto expires = data[QStringLiteral("expires")].toInteger();
  if (expires <= 0)
  {
    error_ = tr("The server returned an invalid pairing expiry.");
    return;
  }
  pairingCodeText_ = data[QStringLiteral("code")].toString();
  pairingExpires_ = expires;
}

// -------------------------------------------------------------------------------------------------

auto SyncView::showDevices(const QJsonValue& data) -> void
{
  const auto current = client_.deviceId();
  QVariantList devices;
  const auto rows = data.toArray();
  devices.reserve(rows.size());

  for (const auto& row : rows)
  {
    const auto id = row[QStringLiteral("device")].toString();
    const auto added = row[QStringLiteral("added")].toInteger();
    if (id.isEmpty() || added <= 0)
    {
      error_ = tr("The server returned invalid device details.");
      return;
    }

    devices.append(QVariantMap{{QStringLiteral("id"), id}, {QStringLiteral("added"), added},
                               {QStringLiteral("thisDevice"), id == current}});
  }
  devices_ = std::move(devices);
}
