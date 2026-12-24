import contextlib
import importlib
import io
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch


sys.dont_write_bytecode = True
style = importlib.import_module("check-style")


def findings(source, rule):
    return [line for line, found, _ in style.check(source) if found == rule]


class CheckStyleTest(unittest.TestCase):
    def test_columns_include_comments_and_separator_indent(self):
        self.assertEqual(findings("//" + "x" * 99, "1"), [1])
        self.assertEqual(findings("  // " + "-" * 95, "1"), [])
        self.assertEqual(findings("  // " + "-" * 94, "1"), [1])

    def test_blank_lines_reset_run_but_braces_and_comments_do_not(self):
        block = "auto f() -> void\n{\n" + "  x++;\n" * 5
        body = "  {\n" + "    x++;\n" * 3 + "  }\n  // not blank\n  x++;\n}\n"
        self.assertEqual(findings(block + body, "2"), [14])
        self.assertEqual(findings(block + "\n" + body, "2"), [])

    def test_lambda_body_not_surrounding_call(self):
        source = "auto f() -> void\n{\n  run([&](auto x) -> void {\n"
        self.assertEqual(findings(source + "    x++;\n" * 5 + "  });\n}", "5"), [])
        self.assertEqual(findings(source + "    x++;\n" * 6 + "  });\n}", "5"), [3])
        self.assertEqual(findings("auto x = [] { return values[one[two]]; };", "5"), [])

    def test_calls_in_arguments_and_control_statements(self):
        source = """auto example() -> void
{
  f(x.data(), x.size());
  f(a(b()), c());
  if (test())
    run();
  if (first() && second()) {}
  auto total = (first()) + (second());
  outer(first() == second());
  auto result = first() || second();
  first(); second();
  check(first()) == second();
  outer(first(), second());
}
"""
        self.assertEqual(findings(source, "6"), [7, 8, 9, 10, 12])

    def test_calls_in_braced_arguments(self):
        self.assertEqual(findings("std::as_bytes(std::span{text.data(), text.size()});", "6"), [])
        self.assertEqual(findings("f(Span{a.data() + a.size(), b.size()});", "6"), [1])
        self.assertEqual(findings("auto f() -> void { a.data(), a.size(); }", "6"), [1])

    def test_contract_clauses_are_not_calls(self):
        source = """auto f() -> int
  EPM_PRE(ready())
  EPM_POST(result, valid(result));
auto g() -> int EPM_PRE(ready())
{
  return value();
}
"""
        self.assertEqual(findings(source, "6"), [])
        self.assertEqual(findings(source.replace("ready()", "ready() && enabled()", 1), "6"), [2])

    def test_qt_literal_macros_are_not_calls(self):
        for macro, literal in [
            ("QStringLiteral", '"text"'),
            ("QByteArrayLiteral", '"text"'),
            ("QLatin1String", '"text"'),
            ("QLatin1Char", "'x'"),
        ]:
            with self.subTest(macro=macro):
                self.assertEqual(findings(f"value() == {macro}({literal});", "6"), [])

    def test_separate_calls_joined_by_operators(self):
        for expression in ["a.data() + a.size()", "x.size() != y.size()"]:
            with self.subTest(expression=expression):
                self.assertEqual(findings(f"{expression};", "6"), [1])

    def test_calls_inside_comments_macros_and_literals_are_ignored(self):
        source = r'''#define IGNORE f() \
  + g()
auto f() -> void
{
  auto number = 1'000;
  auto text = u8"\"} f() && g()";
  auto raw = R"tag(
    )" };
    f() + g()
  )tag";
  /* f() + g() */
  // f() + g() \
     f() + g()
  auto actual = f() + g();
}
'''
        self.assertEqual(findings(source, "6"), [14])

    def test_separators_only_between_consecutive_named_definitions(self):
        source = """namespace
{
  auto a() -> void {}

  template <class T> auto b() -> void {}
  auto c() -> void;
  auto d() -> void {}
}
auto e() -> void {}
"""
        self.assertEqual(findings(source, "8"), [5])
        self.assertEqual(findings(source.replace("  template", "  // " + "-" * 95 + "\n  template"),
                                  "8"), [])
        self.assertEqual(findings(source.replace("  template", "  /* // ---- */\n  template"),
                                  "8"), [6])

    def test_baseline_is_per_file_and_full_check_rejects_stale_entries(self):
        with tempfile.TemporaryDirectory() as directory:
            todo = Path(directory) / "style-todo.txt"
            todo.write_text("old.cpp\nclean.cpp\n", encoding="utf-8")
            clang = [("old.cpp", 4, "3", "long function")]
            python = [("new.cpp", 7, "1", "long line")]
            with (
                patch.object(style, "TODO", todo),
                patch.object(style, "source_files", return_value=["old.cpp", "clean.cpp", "new.cpp"]),
                patch.object(style, "python_findings", return_value=python),
                patch.object(style, "clang_findings", return_value=(clang, [])),
                patch("sys.argv", ["check-style.py", "--clang-tidy", "clang-tidy"]),
                contextlib.redirect_stdout(io.StringIO()) as output,
            ):
                self.assertEqual(style.main(), 1)
            self.assertIn("new.cpp:7: rule 1:", output.getvalue())
            self.assertIn("clean.cpp:1: rule todo:", output.getvalue())
            self.assertNotIn("old.cpp:", output.getvalue())

    def test_clang_header_findings_are_debt_but_trailing_returns_are_not(self):
            with tempfile.TemporaryDirectory() as directory:
                root = Path(directory)
                build = root / "build" / "checks"
                build.mkdir(parents=True)
                (build / "compile_commands.json").write_text(json.dumps([
                    {"file": "app.cpp", "directory": directory}
                ]), encoding="utf-8")
                header = root / "apps" / "app.hpp"
                header.parent.mkdir()
                header.write_text("""class Example
{
  Q_INVOKABLE
  int example();
Q_SIGNALS:
  void changed();
private:
  int helper();
};
""", encoding="utf-8")
                output = (
                    f"{header}:2:1: error: missing special members "
                    "[cppcoreguidelines-special-member-functions,-warnings-as-errors]\n"
                    f"{header}:4:7: error: Qt invokable "
                    "[modernize-use-trailing-return-type,-warnings-as-errors]\n"
                    f"{header}:6:8: error: Qt signal "
                    "[modernize-use-trailing-return-type,-warnings-as-errors]\n"
                    f"{header}:8:7: error: use a trailing return type "
                    "[modernize-use-trailing-return-type,-warnings-as-errors]\n"
                )
                with (
                    patch.object(style, "ROOT", root),
                    patch.object(style.subprocess, "run", return_value=subprocess.CompletedProcess(
                        [], 1, stdout=output
                    )),
                ):
                    debt, errors = style.clang_findings("clang-tidy", ["app.cpp", "apps/app.hpp"], False)
                self.assertEqual(debt, [("apps/app.hpp", 2, "7", "missing special members")])
                self.assertEqual(len(errors), 1)
                self.assertIn("use a trailing return type", errors[0])


if __name__ == "__main__":
    unittest.main()
