# C++ code style

Use two spaces, no tabs, and Allman braces. Keep definitions and expressions
small enough to read without scanning unrelated code.

| Rule | Requirement | Check |
| --- | --- | --- |
| 1 | At most 100 columns. A `// ----` separator ends at column 100, including its indentation. | `check-style.py`; `.clang-format` wraps where possible |
| 2 | In a function body, use a blank line after at most eight code lines. Lines containing only braces or comments do not count, but only a blank line resets the count. | `check-style.py` |
| 3 | Functions are at most 40 lines with at most three levels of nesting. | clang-tidy `readability-function-size` |
| 4 | A long type used twice gets a `using` alias named for what it represents. | Review |
| 5 | Extract a lambda body longer than five lines into a named function. | `check-style.py` |
| 6 | Use one call per statement, plus calls nested in its arguments. Never join separate calls with operators such as `&&`, `\|\|`, `==`, or `+`. | `check-style.py` |
| 7 | Prefer the rule of zero. If a class declares a destructor or any copy or move operation, declare all five (including `= default` or `= delete`); only resource wrappers implement their own. | clang-tidy `cppcoreguidelines-special-member-functions` checks completeness; review checks ownership and rule-of-zero choices |
| Return types | Use trailing return types, including on lambdas. Qt signals and `Q_INVOKABLE` declarations keep classic return syntax; ordinary definitions still use trailing return types. | clang-tidy `modernize-use-trailing-return-type` where supported; review lambdas and Qt exceptions |
| Definitions | Qualify definitions in `.cpp`; do not open namespace blocks there except anonymous namespaces. | Review |
| 8 | Put a `// ----` separator between consecutive named function definitions in the same scope. | `check-style.py` |
| Errors | Use `std::expected` with `std::errc`; no custom error enums in modules. | Review |
| Headers | Give non-module headers include guards. | Review |
| Comments | No comments in C++, except separators and the first line that explains an acronym file name (`// AEAD: ...`). | Review |

## Examples

**2. Blank lines.** Bad:

```cpp
auto prepare() -> void
{
  load();
  parse();
  validate();
  normalize();
  index();
  sort();
  save();
  refresh();
  notify();
}
```

Good:

```cpp
auto prepare() -> void
{
  load();
  parse();
  validate();
  normalize();
  index();
  sort();
  save();

  refresh();
  notify();
}
```

**4. Aliases.** Bad:

```cpp
auto read_manifest() -> std::expected<std::vector<Release>, std::errc>;
auto read_cache() -> std::expected<std::vector<Release>, std::errc>;
```

Good:

```cpp
using ReleaseListResult = std::expected<std::vector<Release>, std::errc>;
auto read_manifest() -> ReleaseListResult;
auto read_cache() -> ReleaseListResult;
```

**6. Calls.** Bad: `return left.size() == right.size();`. Good:

```cpp
const auto left_size = left.size();
return left_size == right.size();
```

Passing independent calls as arguments, as in `f(x.data(), x.size());`, is fine.

**7. Special members.** Bad:

```cpp
struct Report
{
  std::string title;
  ~Report() = default;
};
```

Good:

```cpp
struct Report
{
  std::string title;
};
```

## Running the checks

`python scripts/check-style.py` is the CI check. It reads tracked and
unignored C++ files, including new files. It uses a lightweight token scan, not
a C++ compiler: it skips directives, comments, and literal contents when
parsing, and does not resolve macros or ambiguous C++ syntax.

Run `scripts/tidy.ps1` in the project development environment for the combined
check. clang-tidy analyzes the Windows `checks` compilation database, including
project headers pulled in by those sources. Platform-only sources outside that
database, including the Linux sync server, get the Python check but not this
clang-tidy pass.

`scripts/style-todo.txt` lists existing files with strict style findings.
Those files are skipped by the formatter, and their strict findings do not
fail the check. Trailing-return diagnostics and compilation errors are never
waived. When a file passes both checkers, remove it from the list; the combined
check rejects stale entries. Use `scripts/tidy.ps1 -Audit` to see findings for
listed files too.
