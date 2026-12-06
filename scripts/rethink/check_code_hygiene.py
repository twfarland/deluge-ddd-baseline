#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Deterministic code-hygiene & modularity guard for the DDD replacement stack.

Checks src/core, src/audio, and src/adapters for:
1. Forbidden legacy/hardware dependency leaks (ModelStack, currentSong, deluge/, FatFs, RZA1).
2. Monolithic function length regressions (> --max-func-lines).
3. Giant translation units (> --max-file-lines).
"""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path


FORBIDDEN_RE = re.compile(r"deluge/|ModelStack|currentSong|FatFs|RZA1")


def scan_file_functions(path: Path) -> list[tuple[int, int, str]]:
    lines = path.read_text(encoding="utf-8", errors="replace").splitlines()
    results: list[tuple[int, int, str]] = []
    fn_depth = 0
    start: int | None = None
    sig = ""
    for i, line in enumerate(lines, 1):
        s = line.strip()
        if s.startswith("//"):
            continue
        opens = line.count("{")
        closes = line.count("}")
        if fn_depth == 0:
            if s.startswith("namespace") and opens:
                continue
            if opens and not s.startswith(("struct ", "class ", "enum ", "if", "for", "while", "switch", "else")):
                start = i
                sig = (lines[i - 2].strip() + " " + s) if "(" not in s and i >= 2 else s
                fn_depth = opens - closes
                if fn_depth <= 0:
                    start = None
                    fn_depth = 0
        else:
            fn_depth += opens - closes
            if fn_depth <= 0:
                if start is not None:
                    results.append((i - start + 1, start, sig[:80]))
                fn_depth = 0
                start = None
    return results


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="Check DDD C++ modularity and boundary hygiene")
    ap.add_argument("--root", default=".", help="Repository root")
    ap.add_argument("--max-func-lines", type=int, default=180, help="Hard cap on function length")
    ap.add_argument("--warn-func-lines", type=int, default=90, help="Soft warning threshold")
    ap.add_argument("--max-file-lines", type=int, default=800, help="Hard cap on file length")
    args = ap.parse_args(argv)

    root = Path(args.root).resolve()
    roots = [root / "src" / "core", root / "src" / "audio", root / "src" / "adapters"]
    files: list[Path] = []
    for r in roots:
        if r.exists():
            files.extend(sorted(p for p in r.rglob("*") if p.suffix in (".hpp", ".cpp")))

    errors: list[str] = []
    warnings: list[str] = []
    max_fn = (0, "", 0, "")

    for f in files:
        rel = f.relative_to(root).as_posix()
        text = f.read_text(encoding="utf-8", errors="replace")
        line_count = len(text.splitlines())
        if not rel.startswith("src/adapters/dsp/") and FORBIDDEN_RE.search(text):
            errors.append(f"FORBIDDEN_SYMBOL in {rel}")
        if line_count > args.max_file_lines:
            errors.append(f"FILE_TOO_LARGE: {rel} ({line_count} > {args.max_file_lines} lines)")
        if f.suffix == ".cpp":
            for length, start, sig in scan_file_functions(f):
                if length > max_fn[0]:
                    max_fn = (length, rel, start, sig)
                if length > args.max_func_lines:
                    errors.append(f"FUNC_TOO_LONG: {rel}:{start} ({length} > {args.max_func_lines} lines) {sig}")
                elif length > args.warn_func_lines:
                    warnings.append(f"WARN_FUNC_LEN: {rel}:{start} ({length} lines) {sig}")

    print(f"Scanned {len(files)} C++ files across src/core, src/audio, src/adapters.")
    print(f"Longest function: {max_fn[0]} lines ({max_fn[1]}:{max_fn[2]})")
    if warnings:
        print(f"Soft warnings (>{args.warn_func_lines} lines): {len(warnings)}")
        for w in warnings[:10]:
            print(" ", w)
    if errors:
        for e in errors:
            print("ERROR:", e)
        return 1
    print("CODE_HYGIENE_PASSED")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
