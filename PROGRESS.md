# EPasswordManager — plan and progress

## What we build

An open-source password manager.

- C++ core, CMake, Qt for the screens.
- Now: Windows and Android. Next year (after the Mac): macOS and iPad.
- Everything stays in this folder. Tools go in `tools/` and `.venv/` (git-ignored).

## How each milestone runs

1. Design: I write a short design doc. You approve it.
2. Build: I build it in small steps. One commit for each step.
3. Test: automatic tests pass. I report the output.
4. Your check: you try it. Then the milestone is done.

## Milestones

Each milestone gives you something you can use.

| #   | Milestone    | What you get                                                                            | Design doc    | Status                |
| --- | ------------ | --------------------------------------------------------------------------------------- | ------------- | --------------------- |
| M0  | Tools ready  | A "hello" app runs on your PC and your phone                                            | 01 (approved) | next, waiting your OK |
| M1  | Vault core   | A PC command-line tool: create vault, add, find, generate unique password               | 02 (to write) | —                     |
| M2  | Windows app  | Desktop window: unlock, list, search, add, edit, health report (weak, reused, breached) | 04 (to write) | —                     |
| M3  | Android app  | Same app on your phone, fingerprint unlock                                              | —             | —                     |
| M4  | Sync         | PC and phone stay in sync, automatically, encrypted                                     | 03 (to write) | —                     |
| M5  | Autofill     | Phone fills logins in apps and Chrome; PC fills logins through a browser extension      | 06 (draft)    | —                     |
| M6  | Release      | Windows installer, signed APK, automatic signed updates                                 | 05 (draft)    | —                     |
| M7  | Mac and iPad | Next year, after the Mac                                                                | 01 (approved) | later                 |

## M0 steps (Tools ready)

Windows tools: VS Build Tools 2026 (CMake 4.3.1, Ninja 1.13.2, MSVC 14.52, vcpkg). Approved 2026-12-13.

- [x] 1. Add `.gitignore` (tools/, .venv/, build/)
- [x] 2. Create `.venv/` with aqtinstall only (downloads Qt). aqtinstall 3.3.0.
- [x] 3. Qt for Windows: use existing Qt 6.8.0 LTS at `C:\dev\qt\6.8.0\6.8.0\msvc2022_64` (owner choice B, 2026-12-13). Exception to "all local", like VS.
- [x] 4. Add `tools/env.ps1` (VS dev shell + Qt path, this shell only). Verified: MSVC 19.52 x64, CMake 4.3.1, Ninja 1.13.2, Qt debug DLLs present.
- [x] 5-6. First layout built in one go, then removed (owner wants file by file). Commit 5758308.

### M0 rebuild: modular, file by file (owner decisions 2026-12-13)

Rules: one repo, versioned modules in `modules/<name>`, namespace `epm::<name>`, `.hpp` / `.i.hpp`, no code comments, docs only at the end. Versions chosen at build time (static libs, CMake packages).

- [x] a. Root `CMakeLists.txt` (2 lines)
- [x] b. `modules/crypto`: project, `version.hpp`, `version.cpp`, library target
- [x] c. crypto: C++23 requirement (owner wants newest; `cxx_std_26` not known to CMake 4.3 for MSVC). MSVC gets `/std:c++latest`.
- [x] d. crypto: tests (CTest), only when built alone or with BUILD_TESTING. 1/1 passed.
- [x] e. crypto: install rules + versioned package. Debug (`d` suffix) and Release side by side in `out/packages/epm_crypto/0.1.0`. Compatibility: SameMinorVersion.
- [x] f. Root: `epm_add_module(crypto 0.1)`, switch `EPM_CRYPTO_FROM_PACKAGE`. Source and package modes both configure.
- [x] g. Root presets (Windows debug/release workflows pass; Android untested). Ninja now from VS Build Tools 2026.
- [x] h. Verified with an outside consumer: asks 0.1 -> runs "crypto 0.1.0" (Debug + Release); asks 0.2 or 1.0 -> rejected.
- [x] h2. Windows presets switched to Ninja Multi-Config: one folder `build/windows` (Debug + Release). Crypto alone: `build/crypto`. Android stays one folder per type (multi-config with Qt Android not verified).
- [x] i. libsodium 1.0.22 via vcpkg (VS Build Tools vcpkg, baseline d07e37a8). One `vcpkg.json` per module + root `vcpkg.json` (union, same baseline). vcpkg cache and downloads in `tools/vcpkg/`. crypto: `initialize()` + test. Debug + Release 2/2 passed.
- [x] j. Presets: vcpkg toolchain for all; triplets x64-windows-static-md, arm64-osx, arm64-ios, arm64-android. macOS + iOS presets written, skipped on Windows (condition Darwin). Android + Apple untested.
- Finding: vcpkg's `unofficial-sodium` config works only under the vcpkg toolchain. Consumers of the crypto package must use vcpkg too. Root package mode (`EPM_CRYPTO_FROM_PACKAGE=ON`) configures and builds; link proven when a consumer target exists.
- [x] l. Restructure (owner draft approved): crypto in layout B (`include/`, `source/`, `tests/`, `package.cmake.in`), `scripts/env.ps1`, `tools/` fully ignored, build tree `build/<platform>/<Debug|Release>`. One module alone: `--target epm_crypto`, `ctest -R crypto`. Windows workflows 2/2 passed; crypto alone 2/2 passed.
- [x] m. Module logic + MVP approved: crypto -> vault -> health(generator) -> apps/epm, portable ZIP first. Templates only for small helpers; module APIs are plain functions; std::expected errors; secrets only in SecretBuffer.
- [x] n. crypto: `Error`, `SecretBuffer` (sodium_malloc, zeroed, move-only). 3/3 tests Debug + Release.
- Finding: sodium_malloc costs 3-4 extra pages per allocation (libsodium docs). Use few large secret buffers (key, decrypted vault body), not one per entry password.
- [x] p. Code style (owner choice B): 2 spaces, no tabs, 120 columns, braces on own line (Allman), namespace bodies indented. `.clang-format` + `.editorconfig`; `scripts/format.ps1` (clang-format 19.1.5 from VS 2022). CMake and PowerShell also 2 spaces.
- [x] q. Style: namespace bodies not indented, `.cpp` without namespace blocks, `// ---` separators, errors are `std::errc`, SecretBuffer uses `unique_ptr` + sodium deleter (rule of zero).
- [x] r. Memory-lock flag dropped (owner: overengineered; flipping it gains an attacker nothing). Swap protection stays best effort inside sodium_malloc.
- [x] o1. crypto: `fill_random` (randombytes_buf). 4/4 tests Debug + Release.
- [x] o2. crypto: `derive_key` (Argon2id id13), default 64 MiB / 2 passes; sizes checked against libsodium with static_assert. 5/5 tests. Benchmark on this PC (Release, best of 5, 2 runs): 64 MiB x2 86-90 ms, x4 150-161 ms, x6 222 ms, x8 280-287 ms; 256 MiB x3 535-567 ms. Owner picked default 64 MiB x8 (`kdf_default`).
- [x] o3. crypto: `seal` / `open` (XChaCha20-Poly1305 IETF, layout nonce|ciphertext|tag, associated data). Tests: round trip, empty, random nonce, wrong key, changed body/nonce/header -> bad_message, too short / wrong key size -> invalid_argument. 6/6 Debug + Release.
- [x] s. CMake: shared `epm_module(name SOURCES ... TESTS ...)` in `cmake/EpmModule.cmake` (library, alias, C++23, install, package, tests). Module version is a generated `constexpr` header (`epm/<name>/version.hpp`).
- [x] t. crypto: `SecretText` = `std::vector<char, WipingAllocator<char>>` (wipes on every free; cheap per entry, not swap-locked).
- [x] u. vault module: `Entry` (plain struct; password + notes are SecretText; id 16 random bytes; created/changed/deleted for sync), `new_entry_id()`. 7/7 tests Debug + Release.
- [x] v. vault: `Vault` (add, update, remove as tombstone with content cleared, find by id, case-insensitive search over title/username/url, entries()). 8/8 tests Debug + Release. Out-of-memory from std containers propagates as std::bad_alloc (simplest).
- [x] y. Teacher mode (owner teaches, the student asks until instructions are clear). Trailing return types everywhere incl. main and lambdas; namespace bodies indented; clang-tidy 22.1.8 in `.venv` via `scripts/tidy.ps1` (clean). Commits 4bdcc91, 8d75a0c.
- [x] z1. Rule: never join 2+ calls with an operator in one statement. Library code fixed (879bfbf).
- [x] z2. Tests moved to Catch2 (owner 1a): one check per line, no own check()/main(); 21 test cases. Commit 4e30591.
- [x] z2b. Concepts + compile time (owner 2a, adjusted): `Wipeable`/`WipeableRange` concepts, `wipe(range)`, constrained `WipingAllocator`, `constexpr is_valid(KdfCost)`, `consteval make_kdf_cost` (invalid cost does not compile: C2131). seal/open ByteRange wrappers skipped: std::span already accepts every contiguous byte container. No constinit yet (no runtime-initialized globals). 22 tests, tidy clean.
- [x] z3. `inline namespace v0` in every module, done inside the module files.
- [x] z4. C++20 modules for crypto + vault (owner 1a). Needs CMake policy CMP0155 (cmake_minimum_required 3.28) so .cpp implementation units are scanned. Std headers stay in the global module fragment (no `import std` in CMake 4.3). Result: epm_crypto.lib 211 KB, epm_vault.lib 375 KB (Release), version exported, vault imports epm.crypto, 22/22 tests Debug + Release, install ships .lib + .cppm. clang-tidy fixed (owner option a): preset `checks` builds with clang-cl 22.1.8 from `tools/llvm` (LLVM release verified: 822 MB, .jsonl attestation present, not yet verified) using CMake 4.5.1 from `.venv`; `scripts/tidy.ps1` runs LLVM's own clang-tidy on 28 files incl. .cppm, clean; probe with an old-style function is caught. Clang found missing includes MSVC accepted. Commit 95eb50b. Done = crypto compiles as module into .lib, exports version, vault imports and uses it, tests pass. Known: Xcode generator has no module support; CMake 4.3 has no `import std`.
- [x] h1. health module (owner 1b 2a 3b 4a): crypto `random_index` (randombytes_uniform); `generate_password` (default 20 chars, every chosen set present, Fisher-Yates shuffle); `generate_passphrase` (6 EFF words, ~77 bits); `check` report (weak < 60 bits estimate, reused, older than 365 days). EFF long word list: CC BY 4.0 verified, 7776 words, SHA-256 pinned in CMake, attribution in modules/health/data/NOTICE.md; generated `constexpr std::array<std::string_view, 7776>`. 40/40 tests Debug + Release, clang-tidy clean.
- [x] app1. Qt app `apps/epm` (owner 1a 2b 3a): Material style; screens Unlock/Create, Entries (list + search + lock), Edit (add/edit/delete, show, generate). `epm_app_core` (Session with Q_PROPERTY/signals + EntryModel, QtCore only, pimpl State keeps module types out of moc headers) + `EPasswordManager.exe`. Vault file: %APPDATA%/EPasswordManager/vault.epmv. 43/43 tests Debug + Release (3 app tests: create, add 2, reopen; wrong password; edit/delete/search/generate), clang-tidy clean incl. app. App starts, window renders, closes. Fixes: /utf-8 for all modules (MSVC C5050); moc cannot read trailing return types (C3539) -> classic form in Qt headers only.
- [x] app2. Adaptive layout (>= 720 px: list + editor side by side; narrower: one column), health report screen, Copy with 30 s clearing and Windows clipboard exclusion formats (verified on Microsoft Learn), auto-lock after 5 min idle (activity filter; lock on mobile suspend). 45/45 tests, clang-tidy clean, qmllint: only 'unqualified access' warnings left (cleanup item). Commit 115e8c2.
- [x] app3. Portable ZIP: CPack component `app`, Qt deploy script (windeployqt) + MSVC runtime, `out/package/EPasswordManager-0.1.0-windows-x64.zip` 59.9 MB, 155 files, runs with a clean PATH. Size cleanup later (translations, unused plugins, LTO for the exe).
- [x] auto1. Owner changed plan: Windows has no system password autofill (only passkeys, Microsoft Learn verified) -> owner chose auto-type only (option a), no browser extension.
- [x] auto2. Auto-type (owner 1a-7a): vault `host_of` (constexpr) + `match_window` (title or host, ignore case); app `AutoType`: RegisterHotKey Ctrl+Alt+A, native event filter, confirm dialog with matches + search, unlock-then-continue, SendInput Unicode username/Tab/password/Enter, AttachThreadInput to come to front. Tests 50/50: matching, real Win32 window typing, WM_HOTKEY reaches AutoType. clang-tidy clean. Commits ede2b17, 0f6f358.
- [!] auto3. Not provable in the test harness: window coming to the front on a real key press (Windows foreground rules block the background test process). Owner to check by hand.
- [ ] z6. Owner rules for remaining headers: `.i.hpp` in `impl/`, include guards, acronym line (none left after modules; applies to future headers).
- [x] z5. LTO in Release: measured, not committed. Exes +0-1% (701->704 KB, 687->688 KB, 423->429 KB); .lib files 211->8,834 KB and 375->9,034 KB (LTCG libs hold compiler IR, usable only by the same MSVC version). Owner decision a: no LTO now; later only for the final app executable, measured there. LTO in Release, measure sizes before/after (owner 4a).
- [x] w. vault: own binary format (owner a2). `:codec` encode/decode, internal `:bytes` partition (ByteBuffer concept, put/put_text, bounds-checked Reader, little-endian via std::byteswap). `SecretBytes` added to crypto.
- [x] x. vault: `VaultFile` create/open/save. Header "EPMV"|format u16|passes u32|memory KiB u32|salt(16) is the AEAD associated data; save writes .tmp then renames; open rejects >32 passes or >1 GiB; create refuses an existing file. 28/28 tests Debug + Release, clang-tidy clean. Next: health module.
- [ ] Open: rewrite `docs/design/07` at the end (now stale). Tag `crypto/v0.1.0`?

### Windows C++26 module build

- `windows-gcc` builds and tests crypto, vault, and health in C++26 mode with GCC contracts enabled. It uses its own build directory and the vcpkg `x64-mingw-static` triplet.
- Use [WinLibs GCC 16.2.0 x64 UCRT](https://github.com/brechtsanders/winlibs_mingw/releases/tag/16.2.0posix-14.0.0-ucrt-r2). Extract the archive under `tools/gcc/` so the compiler is at `tools/gcc/mingw64/bin/g++.exe`.
- In the project shell initialized by `scripts/env.ps1`, run `cmake --workflow --preset windows-gcc` with CMake 4.5 or later. This checkout has CMake at `.venv/Scripts/cmake.exe`.
- The Windows Qt app uses MSVC. C++23 is the shared source baseline for the app and cross-platform modules.
- Verified with GCC 16.2.0 and CMake 4.5.1. The workflow built successfully and passed all 42 module tests.
- Contracts: header-only package `modules/contracts` (`epm::contracts`) with `EPM_PRE`, `EPM_POST`, `EPM_ASSERT`. They expand to C++26 contracts only when `__cpp_contracts` is defined; GCC links `stdc++exp`.
- GCC 16.2 drops a `pre` declared in a module interface when the definition is in a module implementation unit (reproduced with a 3-file program). So `derive_key` has `EPM_PRE(is_valid(cost))` on the declaration for later and `EPM_ASSERT(is_valid(cost))` in the body, which checks today. Test `crypto.too low cost stops derive_key` (GCC only) proves the check fires.
- Crypto preconditions (2026-12-21): `seal` and `open` need `key.size() == key_size`, `random_index` needs `upper > 0`, `wipe(data, size)` needs `data != nullptr || size == 0`. These replace the old `invalid_argument` returns. `open` still returns `invalid_argument` for sealed data shorter than `seal_overhead`, because that data comes from files. `fill_random`, `SecretBuffer::allocate` and `initialize` accept every input, so they have no precondition. Tests `crypto.contract stops <function>` (GCC only) cover all five. MSVC 50/50, GCC 47/47, clang-tidy clean.
- `VaultFile::open` rejects a too-low KDF cost in the header with `bad_message`, in every build.
- Verified 2026-12-21: MSVC Debug and Release 51/51, GCC 44/44, clang-tidy clean (`tidy.ps1` now checks only files the checks build compiles).

## Security checklist (tick only when a test proves it)

| #   | Threat                        | Protection                                                 | Milestone     | Status                 |
| --- | ----------------------------- | ---------------------------------------------------------- | ------------- | ---------------------- |
| S1  | Vault file stolen             | Argon2id key + XChaCha20-Poly1305                          | MVP           | tested (file_test)     |
| S2  | Offline guessing              | Argon2id cost; master password strength check              | MVP           | open                   |
| S3  | File tampering                | AEAD over header + body; any change fails                  | MVP           | tested (crypto + file) |
| S4  | Memory, swap, dumps           | SecretBuffer (guard pages, best-effort lock, wipe on free) | MVP           | partly                 |
| S5  | Master password in Qt strings | minimize copies; wipe input buffers                        | MVP (screens) | open                   |
| S6  | Clipboard snooping            | auto-clear; exclude from clipboard history (to verify)     | MVP           | open                   |
| S7  | Malware on unlocked PC        | auto-lock (limit of all managers)                          | MVP           | open                   |
| S8  | Sync server compromised       | server sees only ciphertext                                | M4            | open                   |
| S9  | Fake update                   | signed updates                                             | M6            | open                   |
| S10 | Supply chain                  | one library, frozen vcpkg baseline                         | now           | done                   |
| S11 | Phishing                      | exact domain match                                         | M5            | open                   |
| S12 | Own bugs                      | tests; AddressSanitizer; fuzz file reader; outside review  | ongoing       | partly                 |
| S13 | Data loss                     | temp file + rename; export / backup; recovery kit          | MVP           | open                   |

- [ ] 7. Install JDK, Android SDK/NDK, Qt for Android in `tools/`
- [ ] 8. Build and run on the phone over USB (ADB)
- [ ] 9. Measure idle CPU on PC and battery on phone

Done when: the same app opens on your PC and your phone.

## Decisions

| Decision                                                                                      | Answer                             | Needed by |
| --------------------------------------------------------------------------------------------- | ---------------------------------- | --------- |
| Screens toolkit                                                                               | Qt/QML (approved in 01)            | —         |
| Platforms now                                                                                 | Windows + Android (approved in 01) | —         |
| Sync place: cloud folder, WebDAV, or home Wi-Fi                                               | open                               | M4        |
| Sync events: pull on device events first; cloud push (ntfy/UnifiedPush or FCM) optional later | proposed 2026-12-13                | M4        |
| Your browser on Windows                                                                       | open                               | M5        |
| Where releases and updates are stored                                                         | open                               | M6        |
| License: GPL-3 or MIT                                                                         | open                               | M6        |

## Known limits

- Mac and iPad builds need Xcode on a Mac. Xcode cannot live in this folder.
- iPad with a free Apple ID: reinstall every 7 days (AltServer can automate it).
- Email breach lookup needs a paid HIBP key. Optional.
- Chrome and Edge on Windows install extensions only from their stores (or developer mode).

## Next step

- Wait for owner OK to start M0.
