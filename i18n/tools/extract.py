#!/usr/bin/env python3
"""Collect candidate UI string literals from ZeroGM C++ sources.

Output: JSON with one entry per (file, line, literal) that looks like display
text.  Ids, paths, JSON keys, log lines and icon code points are filtered out so
what is left is what a translator has to look at.
"""

import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SRC = ROOT / "src"
OUT = Path(__file__).resolve().parent.parent / "report.json"

LIT = re.compile(r'"((?:[^"\\]|\\.)*)"')

# Lines whose literals are never shown to the player.
SKIP_LINE = (
    re.compile(r"^\s*#\s*include"),
    re.compile(r"\bLOG_(TRACE|DEBUG|INFO|WARN|ERROR|CRITICAL)\b"),
    re.compile(r"^\s*#\s*define"),
)

# A literal is not UI text when it matches one of these.
SKIP_LITERAL = (
    re.compile(r"^[a-z0-9_]+$"),            # ids, store names, json keys
    re.compile(r"^[A-Z][A-Z0-9_]+$"),       # CONSTANT_NAMES
    re.compile(r"^[\x00-\x1f]"),            # control chars
    re.compile(r"\\u[0-9A-Fa-f]{4}"),       # icon code points
    re.compile(r"^[a-z0-9_-]+\.(json|png|wav|ttf|conf|md|deb)$"),
    re.compile(r"[/\\]"),                   # paths
    re.compile(r"^\d+$"),
    re.compile(r"^%[sd]"),
    re.compile(r"^\s*$"),
    re.compile(r"^[@#$]"),
)

FILES = sorted(
    list(SRC.rglob("*.cpp")) + list(SRC.rglob("*.h")) + list(SRC.rglob("*.c")),
)


def is_ui(text: str) -> bool:
    if len(text) < 2:
        # single letters are shortcuts, keep the few that get displayed
        return False
    return not any(p.search(text) for p in SKIP_LITERAL)


def main() -> int:
    report = {}
    for path in FILES:
        rel = path.relative_to(ROOT).as_posix()
        try:
            lines = path.read_text(encoding="utf-8").splitlines()
        except UnicodeDecodeError:
            continue
        found = []
        for number, line in enumerate(lines, start=1):
            if any(p.search(line) for p in SKIP_LINE):
                continue
            for match in LIT.finditer(line):
                text = match.group(1)
                if is_ui(text):
                    found.append({"line": number, "text": text})
        if found:
            report[rel] = found

    OUT.write_text(json.dumps(report, ensure_ascii=False, indent=1), encoding="utf-8")

    total = sum(len(v) for v in report.values())
    unique = {e["text"] for v in report.values() for e in v}
    print(f"files: {len(report)}  occurrences: {total}  unique: {len(unique)}")
    for rel, entries in report.items():
        print(f"{len(entries):4d}  {rel}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
