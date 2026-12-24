"""Write the ASCII copy of the Public Suffix List that the vault module builds in.

Browsers report host names in punycode, so Unicode rules are converted here.
Usage: python scripts/update-psl.py <commit of github.com/publicsuffix/list>
"""

import pathlib
import sys
import urllib.request

ROOT = pathlib.Path(__file__).resolve().parent.parent
SOURCE = "https://raw.githubusercontent.com/publicsuffix/list/{}/{}"


def fetch(commit: str, name: str) -> str:
    with urllib.request.urlopen(SOURCE.format(commit, name), timeout=60) as response:
        return response.read().decode("utf-8")


def ascii_label(label: str) -> str:
    return label if label.isascii() else "xn--" + label.encode("punycode").decode("ascii")


def ascii_rule(rule: str) -> str:
    prefix = "!" if rule.startswith("!") else ""
    return prefix + ".".join(ascii_label(label) for label in rule.removeprefix("!").lower().split("."))


def main() -> None:
    commit = sys.argv[1]
    lines = fetch(commit, "public_suffix_list.dat").splitlines()
    rules = sorted({ascii_rule(line.split()[0]) for line in lines if line.strip() and not line.startswith("//")})
    header = [
        "// Public Suffix List, converted to punycode by scripts/update-psl.py.",
        f"// Source: https://github.com/publicsuffix/list commit {commit}",
        "// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.",
        "// If a copy of the MPL was not distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.",
    ]
    target = ROOT / "modules" / "vault" / "data" / "public_suffix_list.dat"
    target.write_text("\n".join(header + rules) + "\n", encoding="ascii", newline="\n")
    vectors = ROOT / "modules" / "vault" / "tests" / "data" / "test_psl.txt"
    vectors.write_text(fetch(commit, "tests/test_psl.txt"), encoding="utf-8", newline="\n")
    print(f"{len(rules)} rules")


if __name__ == "__main__":
    main()
