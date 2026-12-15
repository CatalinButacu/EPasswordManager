#include <epm/app/auto_type.hpp>

#include <QCoreApplication>
#include <array>
#include <cstddef>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

using epm::app::AutoType;

// ---------------------------------------------------------------------------------------------------------------------

namespace
{
#ifdef _WIN32
  auto add_key(std::vector<INPUT>& inputs, WORD key) -> void
  {
    INPUT down{};
    down.type = INPUT_KEYBOARD;
    down.ki.wVk = key;
    INPUT up = down;
    up.ki.dwFlags = KEYEVENTF_KEYUP;
    inputs.push_back(down);
    inputs.push_back(up);
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto add_text(std::vector<INPUT>& inputs, const QString& text) -> void
  {
    for (const QChar character : text)
    {
      INPUT down{};
      down.type = INPUT_KEYBOARD;
      down.ki.wScan = character.unicode();
      down.ki.dwFlags = KEYEVENTF_UNICODE;
      INPUT up = down;
      up.ki.dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP;
      inputs.push_back(down);
      inputs.push_back(up);
    }
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto activate_own(HWND own) -> void
  {
    HWND foreground = GetForegroundWindow();
    const DWORD foreground_thread = GetWindowThreadProcessId(foreground, nullptr);
    const DWORD own_thread = GetCurrentThreadId();
    AttachThreadInput(own_thread, foreground_thread, TRUE);
    if (IsIconic(own) != FALSE)
    {
      ShowWindow(own, SW_RESTORE);
    }
    SetForegroundWindow(own);
    AttachThreadInput(own_thread, foreground_thread, FALSE);
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto bring_to_front(HWND window) -> bool
  {
    SetForegroundWindow(window);
    for (int attempt = 0; attempt < 50; ++attempt)
    {
      if (GetForegroundWindow() == window)
      {
        return true;
      }
      Sleep(20);
    }
    return false;
  }
#endif
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::app::type_credentials(quintptr window, const QString& username, const QString& password) -> bool
{
#ifdef _WIN32
  const auto target = reinterpret_cast<HWND>(window);
  if (IsWindow(target) == FALSE)
  {
    return false;
  }
  if (!bring_to_front(target))
  {
    return false;
  }

  std::vector<INPUT> inputs;
  add_text(inputs, username);
  add_key(inputs, VK_TAB);
  add_text(inputs, password);
  add_key(inputs, VK_RETURN);
  const UINT sent = SendInput(static_cast<UINT>(inputs.size()), inputs.data(), sizeof(INPUT));
  SecureZeroMemory(inputs.data(), inputs.size() * sizeof(INPUT));
  return sent == inputs.size();
#else
  return false;
#endif
}

// ---------------------------------------------------------------------------------------------------------------------

AutoType::AutoType(Session& session, QObject* parent) : QObject{parent}, session_{session}
{
#ifdef _WIN32
  registered_ =
      RegisterHotKey(nullptr, epm::app::auto_type_hotkey_id, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, 'A') != FALSE;
  if (registered_)
  {
    QCoreApplication::instance()->installNativeEventFilter(this);
  }
#endif
}

// ---------------------------------------------------------------------------------------------------------------------

AutoType::~AutoType()
{
#ifdef _WIN32
  if (registered_)
  {
    QCoreApplication::instance()->removeNativeEventFilter(this);
    UnregisterHotKey(nullptr, epm::app::auto_type_hotkey_id);
  }
#endif
}

// ---------------------------------------------------------------------------------------------------------------------

auto AutoType::setWindow(QWindow* window) -> void
{
  window_ = window;
}

// ---------------------------------------------------------------------------------------------------------------------

auto AutoType::available() const -> bool
{
  return registered_;
}

// ---------------------------------------------------------------------------------------------------------------------

auto AutoType::targetTitle() const -> QString
{
  return targetTitle_;
}

// ---------------------------------------------------------------------------------------------------------------------

auto AutoType::nativeEventFilter(const QByteArray& eventType, void* message, qintptr* result) -> bool
{
  static_cast<void>(result);
#ifdef _WIN32
  if (eventType != "windows_generic_MSG")
  {
    return false;
  }
  const auto* msg = static_cast<const MSG*>(message);
  if (msg->message != WM_HOTKEY)
  {
    return false;
  }
  if (msg->wParam != epm::app::auto_type_hotkey_id)
  {
    return false;
  }

  HWND window = GetForegroundWindow();
  DWORD owner = 0;
  GetWindowThreadProcessId(window, &owner);
  if (owner == GetCurrentProcessId())
  {
    return true;
  }

  std::array<wchar_t, 512> title{};
  GetWindowTextW(window, title.data(), static_cast<int>(title.size()));
  target_ = reinterpret_cast<quintptr>(window);
  targetTitle_ = QString::fromWCharArray(title.data());
  if (window_ != nullptr)
  {
    const auto own = reinterpret_cast<HWND>(window_->winId());
    activate_own(own);
  }
  emit targetChanged();
  emit requested();
  return true;
#else
  static_cast<void>(eventType);
  static_cast<void>(message);
  return false;
#endif
}

// ---------------------------------------------------------------------------------------------------------------------

auto AutoType::candidates(const QString& search) const -> QVariantList
{
  return session_.candidates(targetTitle_, search);
}

// ---------------------------------------------------------------------------------------------------------------------

auto AutoType::fill(int vaultIndex) -> bool
{
  const auto credentials = session_.credentials(vaultIndex);
  if (!credentials)
  {
    return false;
  }
  return type_credentials(target_, credentials->first, credentials->second);
}

// ---------------------------------------------------------------------------------------------------------------------
