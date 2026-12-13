# Design 07 — Build layout (CMake)

Status: **in M0, clarified while working** (owner asked to design while building)
Date: 2026-12-13

## 1. Folders and targets

```
CMakeLists.txt           root: project name and version, options, adds the folders
CMakePresets.json        one entry for each platform x build type
cmake/
  EpmOptions.cmake       feature switches (editions)
  EpmWarnings.cmake      one warning setup for all targets
core/                    target epm::core  (static library, plain C++20, no Qt)
  include/epm/*.h        public headers
  include/epm/config.h.in  -> generated config.h (version + features)
  src/*.cpp
app/                     target epm_app -> EPasswordManager.exe / .apk  (Qt Quick)
  main.cpp
  Main.qml
tests/                   CTest tests for core (Windows host only)
tools/env.ps1            dev shell + tool paths (this shell only)
```

Link direction: `app -> core`. `tests -> core`. `core` never links Qt.

Why: `core` builds and tests in seconds on any host. The same `core` goes into every app.

## 2. Presets: platform x build type

| Preset             | Platform      | Build type | Tests                   | Status                   |
| ------------------ | ------------- | ---------- | ----------------------- | ------------------------ |
| `windows-debug`    | Windows       | Debug      | yes                     | M0 step 6                |
| `windows-release`  | Windows       | Release    | yes                     | M0 step 6                |
| `android-debug`    | Android arm64 | Debug      | no (cannot run on host) | untested until M0 step 8 |
| `android-release`  | Android arm64 | Release    | no                      | untested until M0 step 8 |
| `macos-*`, `ios-*` | later (M7)    |            |                         |                          |

Preset building blocks (hidden, reused):

- `base`: Ninja, output in `build/<preset>`.
- `debug`, `release`: build type.
- `windows`: MSVC, Qt from `$env:EPM_QT_DESKTOP`. Shown only on a Windows host.
- `android`: Qt Android toolchain from `$env:EPM_QT_ANDROID`, SDK and NDK from env vars.

Rule: no machine paths in the repo. Paths come from environment variables (set by `tools/env.ps1`).

## 3. Editions ("full", "partial")

Editions are feature switches, not presets. One switch for each feature:

| Switch          | Default | Effect when OFF                          |
| --------------- | ------- | ---------------------------------------- |
| `EPM_WITH_SYNC` | ON      | No sync code is compiled                 |
| `EPM_WITH_HIBP` | ON      | No breach-check network code is compiled |

- The switches go into the generated `epm/config.h` as `EPM_WITH_SYNC 1/0`.
- Code that is OFF is not compiled. Less code means less attack surface.
- Example: `cmake --preset windows-release -DEPM_WITH_SYNC=OFF -DEPM_WITH_HIBP=OFF` gives an offline-only build.
- Why not one preset per edition: platform x build type x edition grows too fast.
- Open: what "partial" means for the owner (asked after the Windows run).

## 4. Version

- One source: `project(EPasswordManager VERSION 0.1.0)` in the root `CMakeLists.txt`.
- It flows into `epm/config.h`, the app window, and later the Android `versionCode` and the installer.

## 5. Commands

```powershell
. .\tools\env.ps1                         # once for each shell
cmake --workflow --preset windows-debug   # configure + build + test in one command
cmake --preset windows-release            # or step by step
cmake --build --preset windows-release
ctest --preset windows-release
```
