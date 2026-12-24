"""Check repository C++ style without rewriting sources."""

import argparse
from collections import Counter
import json
import os
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import re
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[1]
SUFFIXES = {".cpp", ".cppm", ".hpp"}
TODO = ROOT / "scripts" / "style-todo.txt"
LIMIT = 100
TOKEN = re.compile(
    r'(?P<directive>^[ \t]*\#(?:\\\n|[^\n])*)'
    r'|(?P<comment>//(?:\\\n|[^\n])*|/\*[\s\S]*?\*/)'
    r'|(?P<literal>(?:u8|[uUL])?R"(?P<delimiter>[^ ()\\\t\r\n]{0,16})'
    r'\([\s\S]*?\)(?P=delimiter)"'
    r'|(?:u8|[uUL])?(?:"(?:\\[\s\S]|[^"\\\n])*"|\'(?:\\[\s\S]|[^\'\\\n])*\'))'
    r'|(?P<code>\d[\w\']*|[A-Za-z_]\w*|::|->|&&|\|\||==|!=|<=|>=|<=>|[^\s])',
    re.MULTILINE,
)
SEPARATOR = re.compile(r"[ \t]*// -{4,}[ \t]*")
OPEN = {"(": ")", "[": "]", "{": "}"}
CONTROL = {"if", "for", "while", "switch", "catch", "else", "do", "try"}
NON_CALL = CONTROL | {
    "alignof", "auto", "decltype", "noexcept", "requires", "sizeof", "typeid",
    "static_cast", "dynamic_cast", "const_cast", "reinterpret_cast", "return",
    "co_return", "throw", "delete", "new", "void", "bool", "char", "int",
    "long", "short", "float", "double", "signed", "unsigned", "constexpr",
    "QStringLiteral", "QByteArrayLiteral", "QLatin1String", "QLatin1Char",
}


def tokenize(source, locations=None):
    words, lines, separators = [], [], set()
    line = 1
    end = 0
    for match in TOKEN.finditer(source):
        line += source.count("\n", end, match.start())
        text = match[0]
        if match["comment"]:
            prefix = source[source.rfind("\n", 0, match.start()) + 1:match.start()]
            if not prefix.strip() and SEPARATOR.fullmatch(text):
                separators.add(line)
        elif not match["directive"]:
            words.append("<literal>" if match["literal"] else text)
            lines.append(line)
            if locations is not None:
                locations.append((line, match.start() - source.rfind("\n", 0, match.start())))
        line += text.count("\n")
        end = match.end()
    return words, lines, separators


def groups(words):
    pairs, parents, stack = {}, [], []
    for i, word in enumerate(words):
        parents.append(stack[-1] if stack else None)
        if word in OPEN:
            stack.append(i)
        elif stack and word == OPEN[words[stack[-1]]]:
            pairs[stack.pop()] = i
    return pairs, parents


def call_name(words, opening):
    i = opening - 1
    if i >= 0 and words[i] == ">":
        depth = 1
        i -= 1
        while i >= 0 and depth and words[i] not in {";", "{", "}", "=", "&&", "||"}:
            depth += (words[i] == ">") - (words[i] == "<")
            i -= 1
        if depth:
            return None
    if i >= 0 and words[i] not in NON_CALL and (
        re.fullmatch(r"[A-Za-z_]\w*", words[i]) or words[i] in {")", "]", "}"}
    ):
        return i
    return None


def definitions(words, pairs, parents):
    starts = {}
    previous = {}
    for i, word in enumerate(words):
        scope = parents[i]
        if word == ";":
            starts[scope] = i + 1
            previous.pop(scope, None)
        if word != "{" or i not in pairs:
            continue
        start = starts.get(scope, 0 if scope is None else scope + 1)
        direct = [j for j in range(start, i) if parents[j] == scope]
        capture = next((j for j in reversed(direct) if words[j] == "[" and words[j + 1] != "["
                        and pairs.get(j, i) < i
                        and (j == start or words[j - 1] in
                             {"=", "(", ",", "return", "co_return", "{", "?", ":"})), None)
        if capture is not None:
            tail = [j for j in direct if j > pairs[capture]]
            if not {words[j] for j in tail} & {"=", ".", ";"}:
                parameters = next((j for j in tail if words[j] == "("
                                   and (j == pairs[capture] + 1 or words[j - 1] == ">")), None)
                yield i, pairs[i], capture, True, None, parameters
                continue

        signature = None
        template_depth = 0
        if len(direct) > 1 and words[direct[0]] in {"public", "protected", "private"}:
            direct = direct[2:]
            start = direct[0] if direct else i
        for j in direct:
            if words[j] == "<" and (template_depth or words[j - 1] == "template"):
                template_depth += 1
            elif words[j] == ">" and template_depth:
                template_depth -= 1
                continue
            if template_depth:
                continue
            if words[j] in CONTROL | {"=", "namespace", "class", "struct", "enum", "requires"}:
                break
            if words[j] == "(" and pairs.get(j, i) < i and call_name(words, j) is not None:
                signature = j
                break
        if signature is not None:
            suffix = [words[j] for j in direct if j > pairs[signature]]
            if ":" in suffix and re.fullmatch(r"\w+", words[i - 1]):
                continue  # A braced member initializer, not the constructor body.
            if "=" not in suffix:
                yield i, pairs[i], start, False, previous.get(scope), signature
                previous[scope] = pairs[i]
                starts[scope] = pairs[i] + 1
                continue

        if any(words[j] in {"namespace", "class", "struct", "enum", *CONTROL}
               for j in direct):
            starts[scope] = pairs[i] + 1
            previous.pop(scope, None)


def check(source):
    words, lines, separators = tokenize(source)
    pairs, parents = groups(words)
    raw = source.splitlines()
    findings = set()

    def report(line, rule, text):
        findings.add((line, rule, text))

    for line, text in enumerate(raw, 1):
        width = len(text.expandtabs(2))
        if line in separators:
            if width != LIMIT or not text.endswith("-"):
                report(line, "1", "separator must end at column 100")
        elif width > LIMIT:
            report(line, "1", f"line is {width} columns (limit 100)")

    bodies = list(definitions(words, pairs, parents))
    for opening, closing, start, is_lambda, previous, _ in bodies:
        first, last = lines[opening], lines[closing]
        code_lines = {lines[i] for i in range(opening + 1, closing)
                      if words[i] not in {"{", "}"}}
        lambda_length = last - first + 1 - (first not in code_lines) - (last not in code_lines)
        if is_lambda and lambda_length > 5:
            report(lines[start], "5", "lambda body exceeds five lines")
        if previous is not None and not any(lines[previous] < sep < lines[start] for sep in separators):
            report(lines[start], "8", "missing separator between function definitions")
        run = 0
        for line in range(first, last + 1):
            if not raw[line - 1].strip():
                run = 0
            elif line in code_lines:
                run += 1
                if run == 9:
                    report(line, "2", "more than eight code lines without a blank line")

    signatures = {signature for *_, signature in bodies if signature is not None}
    contracts = {i for i in pairs if words[i] == "(" and i > 0
                 and words[i - 1] in {"EPM_PRE", "EPM_POST"}}
    calls = {
        i for i in pairs if words[i] == "(" and i not in signatures and i not in contracts
        and call_name(words, i) is not None
    }
    statement_bodies = {body[0] for body in bodies if not body[3]}
    conditions = {
        end for start, end in pairs.items() if words[start] == "(" and start > 0
        and (words[start - 1] in CONTROL or
             (start > 1 and words[start - 1] in {"constexpr", "consteval"}
              and words[start - 2] == "if"))
    }
    # A direct semicolon marks a statement block, where a comma is not an argument separator.
    statement_scopes = {parents[i] for i, word in enumerate(words) if word == ";"}
    argument_scopes = calls | contracts | {
        i for i in pairs if words[i] == "{" and i not in statement_scopes
    }

    def slot(scope):
        while scope is not None and scope not in argument_scopes and words[scope] != "{":
            scope = parents[scope]
        return scope

    # Calls and braced argument lists get their own slots. Ordinary grouping does not.
    slots = {}
    for i, word in enumerate(words):
        scope = parents[i]
        if i in calls:
            scope = slot(scope)
            if slots.get(scope, 0) == 1:
                report(lines[i], "6", "more than one call in a statement or argument")
            slots[scope] = slots.get(scope, 0) + 1
        if word == "," and parents[i] in argument_scopes:
            slots.pop(parents[i], None)
        elif word == ";" or i in conditions or i in statement_bodies:
            slots.pop(slot(scope), None)
    return sorted(findings)


def source_files():
    output = subprocess.check_output(
        ["git", "ls-files", "-z", "--cached", "--others", "--exclude-standard",
         "--", "*.hpp", "*.cpp", "*.cppm"], cwd=ROOT
    )
    return sorted({name for name in output.decode("utf-8").split("\0")
                   if name and (ROOT / name).is_file()})


def python_findings(files):
    for name in files:
        for line, rule, text in check((ROOT / name).read_text(encoding="utf-8-sig")):
            yield name, line, rule, text


CLANG_RULE = {
    "readability-function-size": "3",
    "cppcoreguidelines-special-member-functions": "7",
}
DIAGNOSTIC = re.compile(
    r"^(.+?):(\d+):(\d+): (?:warning|error): (.*?) \[([^\]]+)\]\s*$"
)


def qt_declarations(source):
    locations = []
    words, _, _ = tokenize(source, locations)
    pairs, parents = groups(words)
    starts, signals, declarations = {}, set(), []
    for i, word in enumerate(words):
        scope = parents[i]
        if scope is None or words[scope] != "{":
            continue
        start = starts.get(scope, scope + 1)
        if word == ":" and words[i - 1] in {
            "signals", "Q_SIGNALS", "slots", "Q_SLOTS", "public", "protected", "private",
        }:
            if words[i - 1] in {"signals", "Q_SIGNALS"}:
                signals.add(scope)
            else:
                signals.discard(scope)
            starts[scope] = i + 1
        elif word == ";":
            direct = {words[j] for j in range(start, i) if parents[j] == scope}
            if "(" in direct and (scope in signals or "Q_INVOKABLE" in direct):
                declarations.append((locations[start], locations[i]))
            starts[scope] = i + 1
        elif word == "{" and i in pairs:
            starts[scope] = pairs[i] + 1
    return declarations


def clang_findings(clang_tidy, files, fix):
    build = ROOT / "build" / "checks"
    commands = json.loads((build / "compile_commands.json").read_text(encoding="utf-8"))
    compiled = {Path(command["directory"], command["file"]).resolve() for command in commands}
    sources = [name for name in files if (ROOT / name).resolve() in compiled]
    if not sources:
        raise ValueError("no compiled source files found for clang-tidy")
    arguments = [str(Path(clang_tidy).resolve()), "-p", str(build), "--quiet"]
    if fix:
        # Keep the original fix scope; moc declarations in app headers must stay classic.
        arguments += ["--fix-errors", "--checks=-*,modernize-use-trailing-return-type",
                      "--header-filter=.*modules.*"]
    paths = {(ROOT / name).resolve(): name for name in files}
    findings, errors = set(), set()
    qt = {}
    def run(batch):
        return subprocess.run(arguments + batch, cwd=ROOT, stdout=subprocess.PIPE,
                              stderr=subprocess.STDOUT, encoding="utf-8", errors="replace")

    # One file per process. A fix rewrites shared headers, so it stays a single process.
    jobs = 1 if fix else max(1, min(8, (os.cpu_count() or 2) // 2))
    batches = [sources] if fix else [[source] for source in sources]
    with ThreadPoolExecutor(max_workers=jobs) as pool:
        results = list(pool.map(run, batches))
    for result in results:
        saw_diagnostic = False
        for line in result.stdout.splitlines():
            match = DIAGNOSTIC.fullmatch(line)
            if match:
                saw_diagnostic = True
                path, line_number, column, message, checks = match.groups()
                name = paths.get((ROOT / path).resolve())
                check_name = checks.split(",", 1)[0]
                rule = CLANG_RULE.get(check_name)
                if name is not None and check_name == "modernize-use-trailing-return-type":
                    if name not in qt:
                        qt[name] = qt_declarations((ROOT / name).read_text(encoding="utf-8-sig"))
                    location = (int(line_number), int(column))
                    if any(start <= location <= end for start, end in qt[name]):
                        continue
                if name is not None and rule is not None and not fix:
                    findings.add((name, int(line_number), rule, message))
                else:
                    errors.add(line)
            elif re.search(r"\b(?:fatal error|error|warning):", line):
                errors.add(line)
        if result.returncode not in {0, 1} or (result.returncode and not saw_diagnostic):
            errors.add(result.stdout.strip() or f"clang-tidy exited with {result.returncode}")
    return sorted(findings), sorted(errors)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--audit", action="store_true", help="show findings even for listed files")
    parser.add_argument("--clang-tidy", help="also check the CMake checks build with this executable")
    parser.add_argument("--fix", action="store_true", help="apply only the trailing-return fixes")
    args = parser.parse_args()
    if args.fix and not args.clang_tidy:
        parser.error("--fix requires --clang-tidy")
    try:
        files = source_files()
        findings = list(python_findings(files))
        errors = []
        if args.clang_tidy:
            clang, errors = clang_findings(args.clang_tidy, files, args.fix)
            if args.fix:
                for error in errors:
                    print(error, file=sys.stderr)
                return int(bool(errors))
            findings.extend(clang)
        todo = set() if args.audit else set(TODO.read_text(encoding="utf-8-sig").splitlines())
        dirty = {row[0] for row in findings}
        stale = todo - (dirty if args.clang_tidy else set(files))
        for name in sorted(stale):
            print(f"{name}:1: rule todo: remove clean or missing file from scripts/style-todo.txt")
        visible = [row for row in findings if row[0] not in todo]
        for name, line, rule, text in sorted(visible):
            print(f"{name}:{line}: rule {rule}: {text}", flush=True)
        for error in errors:
            print(error, file=sys.stderr)
        if args.audit:
            print(f"Findings: {dict(sorted(Counter(row[2] for row in findings).items()))}")
            print(f"Files: {len(dirty)} failing, {len(files) - len(dirty)} clean")
        return int(bool(visible or errors or stale))
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        print(f"style check: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
