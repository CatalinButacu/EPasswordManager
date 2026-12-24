# EPasswordManager notices

Copyright (c) 2026 the EPasswordManager authors.

EPasswordManager is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
License, version 3 only (SPDX: `GPL-3.0-only`). See `LICENSE`. It comes with no warranty.

Source code: https://github.com/CatalinButacu/EPasswordManager

## Third-party components

| Component         | Use                                     | License   | Text                                  |
| ----------------- | --------------------------------------- | --------- | ------------------------------------- |
| Qt 6.8.0          | App framework, shipped as separate DLLs | LGPL-3.0  | `licenses/LGPL-3.0.txt` and `LICENSE` |
| libsodium         | Cryptography, linked into the program   | ISC       | `licenses/libsodium-ISC.txt`          |
| EFF Long Wordlist | Passphrase generator                    | CC BY 4.0 | `licenses/EFF-wordlist-NOTICE.md`     |
| Catch2            | Tests only, not shipped                 | BSL-1.0   | —                                     |
| SecLists 10k common passwords | Master password check | MIT | `licenses/SecLists-MIT.txt` |

Qt is used unchanged and loaded from its own DLLs, so you can replace them with your own build of Qt 6.8.0.
Qt source code: https://download.qt.io/archive/qt/6.8/6.8.0/single/

The EFF Long Wordlist is by Joseph Bonneau, Electronic Frontier Foundation, https://www.eff.org/dice,
licensed under https://creativecommons.org/licenses/by/4.0/. It is not changed.

The common password list is from SecLists by Daniel Miessler, https://github.com/danielmiessler/SecLists, MIT licence. Entries with characters other than a-z and 0-9 are left out at build time.
