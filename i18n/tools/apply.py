#!/usr/bin/env python3
"""Wrap user-visible literals in the UI sources with i18n::tr(...).

Only literals that already have an entry in i18n/zh.json are wrapped, so the
dictionary decides what gets translated and the code stays readable. Lines
where a call expression cannot live (preprocessor, constexpr, comparisons) and
format-string calls (they need fmt::runtime) are reported instead of rewritten,
so they can be handled by hand.

Usage
  python apply.py            # rewrite src/view/** and src/app/{app,timer_alerts}.cpp
  python apply.py --check    # report only
"""

import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
ZH = ROOT / "i18n" / "zh.json"

TARGETS_WITH_LITERALS = [
    ROOT / "src" / "view",
    ROOT / "src" / "app" / "app.cpp",
    ROOT / "src" / "app" / "timer_alerts.cpp",
]

# Model files whose literals are display text only. campaign.cpp is not in the
# list: its field labels double as Markdown export/import keys, so those are
# translated where they are drawn instead.
MODEL_FILES = [
    "src/model/dungeon.cpp",
    "src/model/npc.cpp",
    "src/model/roll_tables.cpp",
    "src/model/table_tools.cpp",
    "src/model/dice.cpp",
    "src/model/dice_book.cpp",
]

LIT = re.compile(r'"((?:[^"\\]|\\.)*)"')

# Never touch these lines: a function call cannot appear there, or the literal
# is not display text.
SKIP_LINE = (
    re.compile(r"^\s*#"),
    re.compile(r"\bLOG_(TRACE|DEBUG|INFO|WARN|ERROR|CRITICAL)\b"),
    re.compile(r"\bconstexpr\b"),
    re.compile(r"\bcase\b"),
    re.compile(r"(==|!=)\s*\""),
    re.compile(r"\bassert\b"),
)

FMT_WITH_ARGS = re.compile(r'fmt::format\("((?:[^"\\]|\\.)*)"(\s*,)')
FMT_NO_ARGS = re.compile(r'fmt::format\("((?:[^"\\]|\\.)*)"\)')
ALREADY = re.compile(r'tr\("')

# Positions where the literal is a lookup key, not display text:
#   r["visited"] = true, json.value("visited", false), add("goal", ...)
KEY_POSITION = re.compile(r"(\[|\b(add|value|contains|find|count|at|insert)\()\s*$")

# Two or more adjacent literals: the compiler glues them into one string, so the
# dictionary key is the concatenation. Wrapping the whole run keeps it one
# argument instead of emitting `tr("a") tr("b")`.
LIT_RUN = re.compile(r'(?:"(?:[^"\\]|\\.)*"\s*){2,}')


def decode(literal: str) -> str:
    """C++ literal body -> the key used in zh.json (the value at run time)."""
    out = []
    index = 0
    while index < len(literal):
        char = literal[index]
        if char != "\\" or index + 1 >= len(literal):
            out.append(char)
            index += 1
            continue
        escape = literal[index + 1]
        simple = {"n": "\n", "t": "\t", "r": "\r", "0": "\0", '"': '"', "\\": "\\", "'": "'"}
        if escape in simple:
            out.append(simple[escape])
            index += 2
            continue
        if escape == "x" and index + 3 < len(literal) + 1:
            match = re.match(r"[0-9A-Fa-f]{1,2}", literal[index + 2:])
            if match:
                out.append(chr(int(match.group(0), 16)))
                index += 2 + len(match.group(0))
                continue
        if escape == "u":
            match = re.match(r"[0-9A-Fa-f]{4}", literal[index + 2:])
            if match:
                out.append(chr(int(match.group(0), 16)))
                index += 6
                continue
        out.append(char)
        index += 1
    return "".join(out)


def encode(text: str) -> str:
    return text.replace("\\", "\\\\").replace('"', '\\"')


def sources():
    files = []
    for target in TARGETS_WITH_LITERALS:
        if target.is_dir():
            files.extend(sorted(target.rglob("*.cpp")))
            files.extend(sorted(target.rglob("*.h")))
        elif target.is_file():
            files.append(target)
    for name in MODEL_FILES:
        path = ROOT / name
        if path.is_file():
            files.append(path)
    return files


def ensure_include(text: str) -> str:
    if re.search(r'#include\s+"i18n\.h"', text):
        return text
    lines = text.splitlines(keepends=True)
    insert_at, seen = None, False
    for index, line in enumerate(lines):
        stripped = line.strip()
        if stripped.startswith('#include "'):
            insert_at, seen = index + 1, True
            continue
        if not stripped or stripped.startswith("//") or stripped.startswith("/*") or stripped.startswith("*"):
            if seen:
                continue
            continue
        break
    if insert_at is None:
        return text
    lines.insert(insert_at, '#include "i18n.h"\n')
    return "".join(lines)


def wrap_runs(text: str, keys) -> tuple:
    """Wrap multi-literal runs whose concatenation has a translation."""
    count = 0

    def replace(match):
        nonlocal count
        run = match.group(0)
        before = match.string[:match.start()].rstrip()
        if before.endswith("i18n::tr("):
            return run
        combined = "".join(decode(part) for part in re.findall(r'"((?:[^"\\]|\\.)*)"', run))
        if combined not in keys:
            return run
        count += 1
        body = run.rstrip()
        return f"i18n::tr({body})" + run[len(body):]

    return LIT_RUN.sub(replace, text), count


def main() -> int:
    check_only = "--check" in sys.argv
    zh = json.loads(ZH.read_text(encoding="utf-8"))
    keys = set(zh)

    changed_files, wrapped, fmt_rewrites, manual, run_total = 0, 0, 0, [], 0

    for path in sources():
        rel = path.relative_to(ROOT).as_posix()
        text = path.read_text(encoding="utf-8")
        text, runs = wrap_runs(text, keys)
        run_total += runs
        out_lines = []
        file_changed = runs > 0

        for number, line in enumerate(text.splitlines(keepends=True), start=1):
            current = line

            # fmt::format("literal", ...) -> fmt::format(fmt::runtime(tr("literal")), ...)
            if 'fmt::format("' in current:
                def with_args(match):
                    nonlocal fmt_rewrites
                    if decode(match.group(1)) not in keys:
                        return match.group(0)
                    fmt_rewrites += 1
                    return f'fmt::format(fmt::runtime(i18n::tr("{match.group(1)}")),{match.group(2)}'

                def no_args(match):
                    nonlocal fmt_rewrites
                    if decode(match.group(1)) not in keys:
                        return match.group(0)
                    fmt_rewrites += 1
                    return f'fmt::format(fmt::runtime(i18n::tr("{match.group(1)}")))'

                updated = FMT_WITH_ARGS.sub(with_args, current)
                updated = FMT_NO_ARGS.sub(no_args, updated)
                if updated != current:
                    file_changed = True
                current = updated

            if any(pattern.search(line) for pattern in SKIP_LINE) and current == line:
                for match in LIT.finditer(current):
                    if decode(match.group(1)) in keys:
                        manual.append(f"{rel}:{number}: {match.group(1)}")
                out_lines.append(current)
                continue

            if 'fmt::format("' in current:
                out_lines.append(current)
                continue

            # Plain literals that have an entry.
            def wrap(match):
                nonlocal wrapped
                body = match.group(1)
                if decode(body) not in keys:
                    return match.group(0)
                start = match.start()
                if current[max(0, start - 9):start] == "i18n::tr(":
                    return match.group(0)
                # Continuation of a literal run that is already wrapped.
                before = current[:start].rstrip()
                if before.endswith('"') or before.endswith('\\"'):
                    return match.group(0)
                if KEY_POSITION.search(before):
                    return match.group(0)
                wrapped += 1
                return f'i18n::tr("{body}")'

            updated = LIT.sub(wrap, current)
            if updated != current:
                file_changed = True
            out_lines.append(updated)

        if file_changed:
            result = "".join(out_lines)
            if "i18n::tr(" in result:
                result = ensure_include(result)
            if not check_only:
                path.write_text(result, encoding="utf-8")
            changed_files += 1

    print(f"literal runs wrapped: {run_total}")
    print(f"files changed: {changed_files}  literals wrapped: {wrapped}  fmt rewrites: {fmt_rewrites}")
    if manual:
        print(f"\nneeds a hand ({len(manual)}):")
        for item in manual:
            print("  " + item)
    return 0


if __name__ == "__main__":
    sys.exit(main())
