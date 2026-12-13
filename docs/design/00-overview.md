# Design 00 — Overview: tools and how everything links

Status: explanation for the owner (no decisions inside)
Date: 2026-12-13

## 1. One source, many apps

All code lives once, in this git repo. CMake turns it into one app for each device.

```
                 this repo (one copy of the code)
   core/ (C++: vault, crypto, merge)   platform/ (small OS parts)   app/ (Qt screens, QML)
                               |
                             CMake  (reads CMakeLists.txt + CMakePresets.json)
                               |
            +------------------+-------------------+
            |                                      |
    preset "windows"                        preset "android"
    compiler: MSVC (VS Build Tools 2026)    compiler: NDK clang (tools/android)
    Qt 6.8.0 for Windows (C:\dev\qt)        Qt 6.8.0 for Android (tools/qt) + JDK/Gradle
    libsodium (vcpkg, Windows)              libsodium (vcpkg, Android)
            |                                      |
    EPasswordManager.exe                    EPasswordManager.apk
    CPack -> Windows installer              ADB -> your phone over USB
```

- You change the code once. Both apps get the change at the next build.
- Git keeps the history of the code. Every step is one small commit.

## 2. Tools and their job

| Tool                  | Job                                                       | Where it lives                                     |
| --------------------- | --------------------------------------------------------- | -------------------------------------------------- |
| Git                   | Keeps code history                                        | already installed                                  |
| Python `.venv`        | Holds aqtinstall (downloads Qt kits)                      | `.venv/`                                           |
| CMake 4.3.1 + CTest   | Describes the project once; makes build files; runs tests | VS Build Tools 2026                                |
| Ninja 1.13.2          | Runs the build fast                                       | VS Build Tools 2026                                |
| MSVC 14.52            | C++ compiler for Windows                                  | VS Build Tools 2026                                |
| Qt 6.8.0 (LTS)        | Screens (QML), network, Android packaging                 | `C:\dev\qt\6.8.0` (Windows), `tools/qt/` (Android) |
| vcpkg                 | Downloads and builds libsodium and Catch2 for each target | VS Build Tools 2026                                |
| libsodium             | Crypto: Argon2id, XChaCha20-Poly1305, signatures, random  | built by vcpkg                                     |
| Catch2                | Automatic tests for `core/`                               | built by vcpkg                                     |
| JDK, Android SDK, NDK | Build the Android app                                     | `tools/android/`                                   |
| ADB                   | Installs the app on your phone                            | `tools/android/`                                   |
| CPack (part of CMake) | Makes the Windows installer                               | VS Build Tools 2026                                |

Owner-approved exceptions to "all in this folder": VS Build Tools 2026 and Qt 6.8.0 in `C:\dev\qt` (both already installed).

## 3. How passwords stay in sync

Each device keeps its own full copy of the vault, so it works offline.
One encrypted file sits in a sync place. Only your devices can read it.

```
     PC app                                        phone app
  vault in memory                               vault in memory
  vault.epm on disk                             vault.epm on disk
        \                                            /
         \---- upload / download encrypted file ----/
                          |
                  sync place (to decide at M4:
                  WebDAV server, cloud folder, or home Wi-Fi)
                  sees only encrypted bytes
```

### The sync steps (same on every device)

1. Ask the sync place: did the file change? (ETag). If not, stop. Cost: one tiny request.
2. Download the file.
3. Decrypt it with your key. The key comes from your master password. It never leaves the device.
4. Merge: for each entry, the newer change wins. The older version goes to the entry history. Deleted entries keep a "deleted" mark, so they do not come back.
5. Encrypt the merged vault.
6. Upload it, but only if nobody uploaded in between (If-Match). If someone did, go back to step 1.

### Example

1. You add a Netflix login on the PC.
2. Two seconds later, the PC runs the sync steps and uploads the file.
3. You open the app on the phone. It runs the sync steps.
4. The Netflix login is now on the phone.

## 4. Which milestone builds what

| Milestone | Tools first used                                | Part of the picture         |
| --------- | ----------------------------------------------- | --------------------------- |
| M0        | Git, CMake, Ninja, MSVC, Qt, JDK, SDK, NDK, ADB | Section 1, with a hello app |
| M1        | vcpkg, libsodium, Catch2                        | `core/` vault and crypto    |
| M2        | Qt screens                                      | `app/` on Windows           |
| M3        | Qt for Android                                  | `app/` on the phone         |
| M4        | Qt Network                                      | Section 3                   |
| M5        | Android autofill, browser extension             | Design 06                   |
| M6        | CPack, signing                                  | Design 05                   |
