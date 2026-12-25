# EPasswordManager notices

Copyright (c) 2026 the EPasswordManager authors.

EPasswordManager is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
License, version 3 only (SPDX: `GPL-3.0-only`). See `LICENSE`. It comes with no warranty.

Source code: https://github.com/CatalinButacu/EPasswordManager

## Third-party components

| Component         | Use                                     | License   | Text                                  |
| ----------------- | --------------------------------------- | --------- | ------------------------------------- |
| Qt 6.12.1          | App framework, shipped as separate DLLs | LGPL-3.0  | `licenses/LGPL-3.0.txt` and `LICENSE` |
| libsodium         | Cryptography, linked into the program   | ISC       | `licenses/libsodium-ISC.txt`          |
| OpenSSL           | Multi-lane Argon2id and sync sign-in codes; also HTTPS on Android, where the libraries are shared | Apache-2.0 | `licenses/OpenSSL-Apache-2.0.txt` |
| nlohmann/json     | Sync messages, linked into the program  | MIT       | `licenses/nlohmann-json-MIT.txt`      |
| Nayuki QR Code generator | Authenticator setup QR codes, linked into the program | MIT | `licenses/Nayuki-QR-Code-MIT.txt` |
| EFF Long Wordlist | Passphrase generator                    | CC BY 4.0 | `licenses/EFF-wordlist-NOTICE.md`     |
| Catch2            | Tests only, not shipped                 | BSL-1.0   | —                                     |
| SecLists 10k common passwords | Master password check | MIT | `licenses/SecLists-MIT.txt` |
| Public Suffix List | Website matching for autofill | MPL-2.0 | `licenses/MPL-2.0.txt` |

Qt is used unchanged and loaded from its own DLLs, so you can replace them with your own build of Qt 6.12.1.
Qt source code: https://download.qt.io/official_releases/qt/6.12/6.12.1/

The EFF Long Wordlist is by Joseph Bonneau, Electronic Frontier Foundation, https://www.eff.org/dice,
licensed under https://creativecommons.org/licenses/by/4.0/. It is not changed.

The common password list is from SecLists by Daniel Miessler, https://github.com/danielmiessler/SecLists, MIT licence. Entries with characters other than a-z and 0-9 are left out at build time.

The Public Suffix List is from https://publicsuffix.org/, licensed under the Mozilla Public License 2.0. Its rules are converted to punycode by `scripts/update-psl.py`; the source commit is in the header of the data file.
