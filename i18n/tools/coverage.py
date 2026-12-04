#!/usr/bin/env python3
"""Report UI literals that are still shown in English.

Re-scans the sources, skips literals that are already wrapped in i18n::tr(...),
and prints the rest per file so the remaining gaps can be closed by hand.

Usage: python coverage.py [--all]
"""

import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SRC = ROOT / "src"
ZH = ROOT / "i18n" / "zh.json"

LIT = re.compile(r'"((?:[^"\\]|\\.)*)"')

SKIP_LINE = (
    re.compile(r"^\s*#"),
    re.compile(r"\bLOG_(TRACE|DEBUG|INFO|WARN|ERROR|CRITICAL)\b"),
    re.compile(r"\bconstexpr\b"),
)

SKIP_LITERAL = (
    re.compile(r"^[a-z0-9_]+$"),
    re.compile(r"^[A-Z][A-Z0-9_]+$"),
    re.compile(r"^[\x00-\x1f]"),
    re.compile(r"\\u[0-9A-Fa-f]{4}"),
    re.compile(r"^[a-z0-9_-]+\.(json|png|wav|ttf|conf|md|deb)$"),
    re.compile(r"[/\\]"),
    re.compile(r"^\d+$"),
    re.compile(r"^%[sd]"),
    re.compile(r"^\s*$"),
    re.compile(r"^[@#$]"),
    re.compile(r"^(d%|\d*d\d+|kh\d+|kl\d+|dl\d+|dh\d+)$"),
)


def main() -> int:
    show_all = "--all" in sys.argv
    keys = set(json.loads(ZH.read_text(encoding="utf-8")))
    total = 0
    for path in sorted(list(SRC.rglob("*.cpp")) + list(SRC.rglob("*.h"))):
        rel = path.relative_to(ROOT).as_posix()
        if "i18n" in rel:
            continue
        gaps = []
        for number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), start=1):
            if any(p.search(line) for p in SKIP_LINE):
                continue
            # A line that starts with a literal is a continuation of a run that
            # apply.py wraps as a whole.
            if line.strip().startswith('"'):
                continue
            for match in LIT.finditer(line):
                text = match.group(1)
                if len(text) < 3 or any(p.search(text) for p in SKIP_LITERAL):
                    continue
                before = line[:match.start()].rstrip()
                if before.endswith("i18n::tr(") or before.endswith('"'):
                    continue
                if text in keys:
                    continue
                if not show_all and not re.search(r"[aeiouAEIOU]", text):
                    continue
                gaps.append(f"  {number}: {text[:90]}")
        if gaps:
            total += len(gaps)
            print(f"{rel}  ({len(gaps)})")
            print("\n".join(gaps[:40]))
    print(f"literal gaps: {total}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
