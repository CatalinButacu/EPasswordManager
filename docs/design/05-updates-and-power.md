# Design 05 — Automatic updates, automatic sync, low power

Status: **draft, waiting for owner approval**
Date: 2026-12-13
Changes: replaces D1 risk 3 ("no auto-update") if approved.

## 1. Goal

- App updates install without user input, where the OS allows it.
- Sync runs without user input.
- The app uses almost no battery or CPU when idle.

## 2. Automatic app updates

### 2.1 Trust (both platforms)

- Each release has a small manifest: version, file URL, SHA-256.
- The manifest is signed with an Ed25519 key (libsodium `crypto_sign`, no new library).
- The public key is built into the app. The private key stays offline, never in the repo.
- The app installs only when the signature and the hash match. Otherwise it stops and shows a warning.
- The app never downgrades to an older version.

Why: the update channel is the biggest attack target of a password manager. A signature check closes it.

### 2.2 Windows

- Check the manifest at most once a day, at app start.
- Download in the background. Verify. Install on next app start.
- Per-user install, so no admin prompt and no user input.
- Status: fully silent is possible.

### 2.3 Android

- Android allows a silent self-update only when all are true (developer.android.com, checked):
  - the app holds `REQUEST_INSTALL_PACKAGES` (user allows "install unknown apps" once),
  - the app declares `UPDATE_PACKAGES_WITHOUT_USER_ACTION`,
  - the app targets a recent API level (the level rises with each Android version),
  - the app updates itself, or is the update owner / installer of record.
- If any condition fails, Android shows one "Update" prompt. The app must handle that case.
- To verify in S1: whether an app first installed with ADB can then update itself silently.

## 3. Automatic sync

- Sync on these events only: app unlock, after a change (wait 2 seconds to group edits), app comes to front.
- No sync timer while the app is open and idle.
- Optional Android background sync: WorkManager, at most every few hours, only on unmetered network. Android minimum interval is 15 minutes.
- Use the ETag of the remote file. If it did not change, the request is tiny and nothing is decrypted.

## 4. Low power rules

1. No polling loops. No timers in the idle state.
2. No background service on Windows. The app does nothing when closed.
3. Network only on events (section 3) and the daily update check.
4. Argon2id (unlock) is slow on purpose, about 0.5 to 1 second, only at unlock. Tune its memory and time per device class.
5. No running animations when idle. Qt Quick draws only when something changes.
6. Measure, do not guess: check idle CPU with Task Manager on Windows and battery stats on Android in S1.

## 5. Open points

- Where the update manifest and files live (for example GitHub Releases). Needs a public place. Owner decides.
- Android silent update after an ADB first install (verify in S1).

## Sources (checked 2026-12-13)

- https://developer.android.com/reference/android/content/pm/PackageInstaller.SessionParams#setRequireUserAction(int) (checked)
- https://developer.android.com/reference/androidx/work/PeriodicWorkRequest (checked)

## 6. Installers first, then self-update (owner, 2026-12-24)

This comes before autofill step 2. Each step ends with its proof.

| # | Step | Proof | State |
| - | ---- | ----- | ----- |
| 1 | Windows installer: per user, no admin, vault kept on uninstall (CPack + Inno Setup) | install, start, uninstall of a test build | done |
| 2 | Release script builds the installer and its checksum | `scripts/ci.ps1` | done |
| 3 | One signed manifest with URL, SHA-256 and size for each platform; (`scripts/make-manifest.ps1`) | unit tests | done; a tag build does not yet fail without the key |
| 4 | Windows self-update: download, check, install silently, restart | test build 0.1.0 becomes 0.1.1; wrong hash, wrong signature and older version are refused | done: full run 0.1.0 to 0.1.1 on 2026-12-24; older, wrong signature and wrong hash refused |
| 5 | Android release APK (owner keystore) and in-app update through `PackageInstaller` | the same on the emulator | |

- NSIS (design 01) is replaced by Inno Setup, because CPack's NSIS script asks for administrator rights.
- `-DEPM_TEST_PROFILE=ON` builds a separate test product with its own vault folder and installer id.
- The installer does not install a browser extension. Chrome-based browsers allow that only from their store.
- Owner only: the Ed25519 update key and the Android release keystore, both backed up outside the repo.

