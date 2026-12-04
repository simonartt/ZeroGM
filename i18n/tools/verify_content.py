#!/usr/bin/env python3
"""Check the translated content JSON against the original from git.

For every file under assets/data it compares the working copy with `git show
HEAD:<path>` and reports structure damage: missing or extra keys, changed ids,
changed numbers, changed entry counts, and inline `{...}` markers that no longer
match. Translation itself only changes text, so any difference here is a bug.

Usage: python verify_content.py [--ref HEAD]
"""

import json
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
DATA = ROOT / "assets" / "data"
MARKER = re.compile(r"\{[^{}]*\}")


def marker_shape(text: str):
    """What a marker has to keep: its kind and, for choices, the option count.

    Translating `{ale|wine}` to `{麦酒|葡萄酒}` is fine; changing the number of
    options or dropping a `{@table}` reference is not.
    """
    shapes = []
    for marker in MARKER.findall(text):
        body = marker[1:-1]
        if body.startswith("@"):
            shapes.append("ref:" + body)
        elif body.startswith("$"):
            shapes.append("var:" + body)
        elif "|" in body:
            shapes.append(f"choice:{body.count('|') + 1}")
        elif re.fullmatch(r"\s*[\d dDkKhHlLrR!<>=+.\-]+\s*", body):
            shapes.append("dice:" + re.sub(r"\s+", "", body))
        else:
            shapes.append("other:" + body)
    # Order may change with the word order; the multiset may not.
    return sorted(shapes)

# Keys whose value is content the translator may rewrite.
TEXT_KEYS = {"name", "category", "description", "label", "title", "detail", "summary", "prompt", "hint", "text"}


def git_show(ref: str, path: Path):
    try:
        raw = subprocess.run(
            ["git", "-C", str(ROOT), "show", f"{ref}:{path.relative_to(ROOT).as_posix()}"],
            capture_output=True,
            check=True,
        ).stdout
    except subprocess.CalledProcessError:
        return None
    return json.loads(raw.decode("utf-8"))


def walk(old, new, where, problems):
    if type(old) is not type(new):
        problems.append(f"{where}: type changed {type(old).__name__} -> {type(new).__name__}")
        return
    if isinstance(old, dict):
        missing = set(old) - set(new)
        added = set(new) - set(old)
        if missing:
            problems.append(f"{where}: keys removed {sorted(missing)}")
        if added:
            problems.append(f"{where}: keys added {sorted(added)}")
        for key in set(old) & set(new):
            child = f"{where}.{key}"
            if key in TEXT_KEYS and isinstance(old[key], str):
                if sorted(marker_shape(old[key])) != sorted(marker_shape(new[key])):
                    problems.append(f"{child}: inline markers changed\n    old {old[key]!r}\n    new {new[key]!r}")
                continue
            walk(old[key], new[key], child, problems)
    elif isinstance(old, list):
        if len(old) != len(new):
            problems.append(f"{where}: list length {len(old)} -> {len(new)}")
        for index, (a, b) in enumerate(zip(old, new)):
            child = f"{where}[{index}]"
            if isinstance(a, str):
                if sorted(marker_shape(a)) != sorted(marker_shape(b)):
                    problems.append(f"{child}: inline markers changed\n    old {a!r}\n    new {b!r}")
                continue
            walk(a, b, child, problems)
    else:
        if old != new:
            problems.append(f"{where}: value {old!r} -> {new!r}")


def main() -> int:
    ref = "HEAD"
    if "--ref" in sys.argv:
        ref = sys.argv[sys.argv.index("--ref") + 1]

    files = sorted(DATA.rglob("*.json"))
    broken, changed, total_problems = 0, 0, 0
    for path in files:
        try:
            new = json.loads(path.read_text(encoding="utf-8"))
        except json.JSONDecodeError as error:
            print(f"BAD JSON {path.relative_to(ROOT)}: {error}")
            broken += 1
            continue
        old = git_show(ref, path)
        if old is None:
            continue
        problems = []
        walk(old, new, path.relative_to(ROOT).as_posix(), problems)
        if problems:
            changed += 1
            total_problems += len(problems)
            print(f"\n== {path.relative_to(ROOT).as_posix()}  ({len(problems)})")
            for problem in problems[:12]:
                print("  " + problem)

    print(f"\nfiles: {len(files)}  with structure problems: {changed}  problems: {total_problems}  bad json: {broken}")
    return 0 if broken == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
