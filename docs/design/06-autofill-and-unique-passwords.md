# Design 06 — Autofill and unique passwords

Status: **draft, waiting for owner approval**
Date: 2026-12-13

## 1. Goal

- Detect the website or app the user is on. No GPS or location is used.
- Offer the matching login and fill it.
- Offer a new unique password on sign-up and password-change forms.
- Every new password is unique.

## 2. Matching (shared, in `core/`)

- A website matches only on its registrable domain (for example `bank.com`), using the Public Suffix List.
- An Android app matches on its package name and signing certificate.
- No match means no fill. This blocks lookalike phishing sites (`bank-login.com` does not match `bank.com`).

Why: exact matching is the main anti-phishing protection a password manager gives.

## 3. Android: Autofill service

- The app registers an Android Autofill service. The user picks it once in system settings.
- Android gives the service the app package and, in browsers, the web domain.
- Chrome supports third-party autofill services natively (Chrome 135+). The user enables "Autofill using another service" in Chrome settings once.
- The service is a small Java/Kotlin class in `platform/android/`. It calls `core/` for matching and decryption.

## 4. Windows: browser extension + local app

- Windows has no system autofill for browsers. A browser extension is needed. Extensions are written in JavaScript, not C++.
- The extension talks to the desktop app over Native Messaging (stdin/stdout, JSON). The host is registered per user under `HKCU`. No admin needed.
- The extension holds no passwords. It asks the desktop app, which must be unlocked.
- Install limits (developer.chrome.com, checked):
  - Chrome and Edge on Windows: extensions must come from the Chrome Web Store (or the Edge store), or be loaded unpacked in developer mode.
  - Firefox: Mozilla signs unlisted add-ons for self-distribution.
- Fallback without an extension: "auto-type" (the app types the username and password into the active window, matched on window title). Weaker against phishing. Optional.

## 5. Unique passwords

- The generator uses libsodium random numbers. Default: 20 characters, all character classes. Passphrase option.
- On save, `core/` checks the new password against all others in the vault. A reused password is blocked by default (override needs a confirm).
- The report (D4) lists all old reused passwords, so the user can change them one by one.
- On a sign-up or change-password form, the app offers a generated password and saves it after submit.

## 6. Open points

- Which browser the owner uses on Windows. This decides the extension store.
- Passkeys (Android Credential Manager): later design.

## Sources (checked 2026-12-13)

- https://android-developers.googleblog.com/2024/10/chrome-3p-autofill-services.html (checked)
- https://developer.chrome.com/docs/extensions/how-to/distribute/install-extensions (checked)
- https://developer.chrome.com/docs/extensions/develop/concepts/native-messaging (checked)
- https://extensionworkshop.com/documentation/publish/signing-and-distribution-overview/ (checked, cost to verify)
- Public Suffix List: https://publicsuffix.org/ (to verify)

## 7. Brave, iPad and the order of work (2026-12-24)

The owner uses Brave on Windows, Android and iPad. Order: Windows first.

- Windows: one Chromium extension for Brave, Chrome and Edge, loaded unpacked in developer mode (free).
- Android: the Autofill service of section 3. That Brave uses it is **not confirmed**. Test it before any promise.
- iPad: extensions do not apply. It needs an AutoFill Credential Provider extension, and Apple allows that entitlement only with a **paid** developer account. This breaks the "free only" rule, so it waits for an owner decision.
- That Brave on iPad offers third-party AutoFill is **not confirmed**. The thread found is from 2020 and 2021.

Windows steps, each with its proof:

1. Website matching by registrable domain. Proof: unit tests with lookalike domains.
2. Native Messaging host, talking only to the app of the current user, limited to our extension id. Proof: tests with a wrong sender and a locked app.
3. Extension: fill a login. Proof: a local test page in Brave.
4. Extension: offer to save a new login. Proof: the same test page.

Fill behaviour (owner, 2026-12-24): an icon in the login field, one click to fill. Nothing fills by itself.

Rule for steps 2 to 4: the extension takes the page address from the browser (`sender.url` or `sender.origin` in the
service worker), never from text that the content script sends. Otherwise a page could claim the address of another site.

To verify: the registry key Brave reads for Native Messaging hosts.

Sources (opened 2026-12-24):

- https://developer.apple.com/forums/thread/655154 (paid account needed)
- https://community.brave.app/t/autofill-passwords-integration-in-ios-missing/182859 (old)
- https://android-developers.googleblog.com/2025/02/chrome-3p-autofill-services-update.html (Chrome 135+, does not name Brave)

