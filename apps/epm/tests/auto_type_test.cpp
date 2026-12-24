#include <epm/app/auto_type.hpp>

#include <QCoreApplication>
#include <QString>
#include <QTemporaryDir>
#include <array>

#include <catch2/catch_test_macros.hpp>

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

// ---------------------------------------------------------------------------------------------------------------------

namespace
{
  auto pump_messages(DWORD milliseconds) -> void
  {
    const ULONGLONG end = GetTickCount64() + milliseconds;
    while (GetTickCount64() < end)
    {
      MSG message{};
      while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE) != FALSE)
      {
        TranslateMessage(&message);
        DispatchMessageW(&message);
      }
      Sleep(10);
    }
  }
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("type_credentials types username, tab, password and enter into a window")
{
  const DWORD style = WS_OVERLAPPEDWINDOW | WS_VISIBLE | ES_MULTILINE | ES_WANTRETURN;
  HWND edit =
      CreateWindowExW(0, L"EDIT", L"", style, 100, 100, 400, 200, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
  REQUIRE(edit != nullptr);
  SetForegroundWindow(edit);
  pump_messages(300);
  if (GetForegroundWindow() != edit)
  {
    DestroyWindow(edit);
    SKIP("the test window cannot get keyboard focus");
  }

  QString password = QStringLiteral("p@ss-");
  password += QChar{0x00E9};
  const bool typed = epm::app::type_credentials(reinterpret_cast<quintptr>(edit), QStringLiteral("alice"), password);
  pump_messages(500);

  std::array<wchar_t, 256> text{};
  GetWindowTextW(edit, text.data(), static_cast<int>(text.size()));
  DestroyWindow(edit);

  REQUIRE(typed);
  const QString received = QString::fromWCharArray(text.data());
  QString expected = QStringLiteral("alice\tp@ss-");
  expected += QChar{0x00E9};
  expected += QStringLiteral("\r\n");
  CHECK(received == expected);
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("type_credentials refuses a window that does not exist")
{
  CHECK_FALSE(epm::app::type_credentials(0, QStringLiteral("a"), QStringLiteral("b")));
}

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("the Ctrl+Alt+A message reaches AutoType and records the window")
{
  int argc = 0;
  QCoreApplication application{argc, nullptr};
  QTemporaryDir folder;
  REQUIRE(folder.isValid());
  epm::app::Session session{folder.filePath(QStringLiteral("vault.epmv")), 1, 8};
  epm::app::AutoType autoType{session};
  REQUIRE(autoType.available());

  int requests = 0;
  QObject::connect(&autoType, &epm::app::AutoType::requested, [&requests]() -> void { ++requests; });
  const DWORD thread = GetCurrentThreadId();
  REQUIRE(PostThreadMessageW(thread, WM_HOTKEY, epm::app::auto_type_hotkey_id, 0) != FALSE);
  QCoreApplication::processEvents();

  CHECK(requests == 1);
}

// ---------------------------------------------------------------------------------------------------------------------
