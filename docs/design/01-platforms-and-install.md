# Design 01 — Platforms, compatibility and install

Status: **approved 2026-12-13** (Phase 1 = Windows + Android)
Date: 2026-12-13

## 1. Goal

- Run one app on Windows, macOS, iPadOS and Android.
- Keep one codebase. Keep it simple.
- Install without the Play Store or the App Store.
- Keep every tool and file inside this project folder (except Xcode on the Mac).

## 2. Principles

1. Keep the platform-specific code small and in one place.
2. Use the fewest libraries possible. Every library must build on all 4 targets.
3. Use one file format for the vault on every device.
4. Use no home-made crypto.

## 3. Structure (three layers)

```
EPasswordManager/
  core/        C++20 + libsodium and OpenSSL. No Qt. No OS headers.
               vault format, crypto, password reports, sync merge.
  platform/    one small interface, one folder for each OS:
               secure key storage, biometric unlock, app data path.
  app/         Qt 6 / QML user interface. Qt Network for HIBP calls.
  tests/       Catch2 tests for core/.
  docs/        design documents.
  tools/       local toolchain (git-ignored).
```

Rules:

- `core/` uses libsodium and OpenSSL for crypto. Its tests run on any host in seconds.
- `app/` depends on `core/` and `platform/`. It never calls OS APIs directly.
- `platform/` has one header (`platform.h`) and one `.cpp` for each OS.

Why:

- Most bugs and all security logic live in `core/`. It stays easy to test.
- Qt is the one C++ UI toolkit that targets all 4 systems from one CMake project.
- Qt Network replaces curl. That is one fewer library to cross-compile.

## 4. Compatibility rules

- Language: C++20. MSVC, Apple Clang and Android NDK Clang support it.
- Vault file: versioned header, fixed byte order (little-endian), UTF-8 text.
  The same file opens on every device.
- Each entry carries an id and a change time. Sync merge needs both.
- No OS-specific code outside `platform/`.

### Vault file header

All integer fields are unsigned and little-endian. The whole header is authenticated
as associated data for the XChaCha20-Poly1305 payload.

| Field | Format 1 | Format 2 |
| --- | --- | --- |
| Magic `EPMV` | 4 bytes | 4 bytes |
| Format number | 2 bytes (`1`) | 2 bytes (`2`) |
| Argon2id passes | 4 bytes | 4 bytes |
| Argon2id memory in KiB | 4 bytes | 4 bytes |
| Argon2id lanes | Implicitly 1 | 4 bytes |
| Salt | 16 bytes | 16 bytes |

New vaults use format 2 with Argon2id v1.3 at 12 passes, 64 MiB, and 4 lanes. The memory stays at 64 MiB because an iOS autofill extension has little memory.
One lane uses libsodium; multiple lanes use OpenSSL. The worker thread count
is not stored and does not affect the key. The reader accepts 1–16 lanes,
1–32 passes, and 8 KiB per lane up to 1 GiB total. Format 1 vaults keep their
original header layout and key derivation on open, save, backup, and sync.

## 5. Build hosts

| Target  | Built on    | Toolchain                                   |
| ------- | ----------- | ------------------------------------------- |
| Windows | Windows PC  | Qt 6.8.0 + MSVC (VS Build Tools 2026)       |
| Android | Windows PC  | Qt 6 for Android, NDK, SDK, JDK in `tools/` |
| macOS   | MacBook Air | Qt 6 in `tools/`, Xcode (system install)    |
| iPadOS  | MacBook Air | Qt 6 for iOS in `tools/`, Xcode             |

- One CMake project. One CMake preset for each target.

## 6. Install on each platform (no stores)

| Platform | Package                                     | Signing                                                      | Install                                           | Cost | Limit                            |
| -------- | ------------------------------------------- | ------------------------------------------------------------ | ------------------------------------------------- | ---- | -------------------------------- |
| Windows  | per-user installer, no admin (CPack + NSIS) | none at first; SHA-256 + minisign signature for each release | run installer                                     | free | SmartScreen warning until signed |
| Android  | APK                                         | own release keystore                                         | ADB from the PC, or "advanced flow" on the device | free | see 6.2                          |
| macOS    | DMG (macdeployqt)                           | ad-hoc signature                                             | drag to Applications                              | free | Gatekeeper prompt on other Macs  |
| iPadOS   | app installed from Xcode                    | free Apple ID (personal team)                                | Xcode, cable or Wi-Fi                             | free | expires after 7 days             |

### 6.1 Windows

- Install to the user profile. No admin rights needed.
- Free signing exists (SignPath Foundation), but it needs automated CI builds from a public repo. Decide this later.

### 6.2 Android

- Google now requires developer verification for apps. It started on 2026-09-30 in 4 countries (participating stores only) and expands to all countries in 2027.
- ADB installs are exempt. We install from the PC over ADB.
- A free "limited distribution" account also exists (up to 50 devices, no government ID).

### 6.3 macOS

- Apple documents "Open Anyway" in System Settings > Privacy & Security for apps that are not notarized.
- To verify: whether an app built on the same Mac (no quarantine flag) opens without any prompt.

### 6.4 iPadOS (weakest platform)

- Development is free. A free Apple ID (Xcode "Personal Team") can build, run and debug on your own iPad and Mac.
- Daily use with a free Apple ID: the app expires after 7 days. Rebuild and reinstall from Xcode. Keep the same bundle ID. Never delete the app first. Max 3 apps per device.
- Daily use with the paid program ($99 a year): install lasts much longer, TestFlight. Decide later. Code does not change.
- Project uses Qt 6.8 LTS (decided 2026-12-13). Its Xcode, iPadOS and macOS minimums are to verify before M7. (Qt 6.12 needs Xcode 16, iPadOS 18+, macOS 14.4+.)
- To verify on a real device: app data survives the 7-day reinstall.

### 6.5 Automatic 7-day refresh

- AltStore Classic + AltServer (Windows or Mac): refreshes sideloaded apps in the background. Free Apple ID. PC must run AltServer.
- Sideloadly (Windows or Mac): a background daemon re-signs apps before they expire. USB or same Wi-Fi.
- Both ask for the Apple ID password. Use a separate Apple ID only for this. Never your main one.
- Both install an `.ipa` file. Building the `.ipa` still needs macOS.

### 6.6 Phasing (owner has no Mac until next year)

- Phase 1 (now): Windows and Android only. Keep `core/` and `app/` Apple-ready.
- Phase 2 (Mac bought): macOS and iPad builds, then AltServer or Sideloadly for the 7-day refresh.
- Optional bridge (not recommended now): build the `.ipa` on a GitHub Actions macOS runner (free on public repos only), install from Windows with AltServer. It breaks the "all local" rule.
- To verify before M7: the owner's iPad and the future Mac meet the Qt 6.8 minimums.

## 7. Risks

1. **Uninstall wipes the vault on iPad and Android.** The OS deletes app data. Export, backup or sync must exist before mobile ships. On iPad, data after the 7-day reinstall is not yet verified.
2. **A lost Android keystore blocks updates.** A new key means uninstall, which means data loss. Back it up outside the repo. Never commit it.
3. **In-app updates.** Windows and Android verify signed manifests and package hashes before installing on request. Android asks for system confirmation.
4. **Qt license on iOS.** Qt is linked statically on iOS. LGPL then adds relinking duties. GPL-3 for this app avoids that. To verify against Qt licensing pages before the license decision.
5. **Local toolchain.** To verify: vcpkg builds libsodium for x64-windows and arm64-android. Android needs a JDK in `tools/`.

## 8. Not in this design

- Vault format details (design 02).
- Sync transport (design 03).
- Reports and HIBP (design 04).

## Sources (checked 2026-12-13)

- Apple memberships: https://developer.apple.com/support/compare-memberships/ (checked)
- Apple programs: https://developer.apple.com/programs/ (checked)
- Gatekeeper: https://support.apple.com/guide/security/gatekeeper-and-runtime-protection-sec5599b66df/web (checked)
- Open non-notarized app: https://support.apple.com/en-us/102445 (checked)
- Android verification: https://developer.android.com/developer-verification (checked)
- SignPath Foundation: https://signpath.org/ (secondary sources, to verify)
- Qt licensing on iOS: to verify
