#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Deterministic code-hygiene & modularity guard for the DDD replacement stack.

Checks src/core, src/audio, src/adapters, and src/firmware/rza1_oled for:
1. Forbidden legacy/hardware dependency leaks (ModelStack, currentSong, deluge/, FatFs, RZA1 in core/audio/adapters;
   ModelStack, currentSong in firmware composition root).
2. Monolithic function length regressions (> --max-func-lines).
3. Giant translation units (> --max-file-lines).
4. Excessive function parameter counts (> --max-params).
"""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path


FORBIDDEN_CORE_RE = re.compile(r"deluge/|ModelStack|currentSong|FatFs|RZA1")
FORBIDDEN_FIRMWARE_RE = re.compile(r"ModelStack|currentSong")
FORBIDDEN_GOTO_RE = re.compile(r"\bgoto\b")
FORBIDDEN_RAW_ALLOC_RE = re.compile(r"\b(?:malloc|calloc|realloc|free)\s*\(|\bnew\s+[A-Za-z_:]")


def strip_comments_and_strings(text: str) -> str:
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    text = re.sub(r"//[^\n]*", "", text)
    text = re.sub(r'"(?:\\.|[^"\\])*"', '""', text)
    return text


def count_signature_params(sig: str) -> int:
    m = re.search(r"\(([^()]*)\)\s*(?:const|noexcept|override|final|:|->|\s)*$", sig)
    if not m:
        return 0
    pstr = m.group(1).strip()
    if not pstr or pstr == "void":
        return 0
    depth = 0
    commas = 0
    for ch in pstr:
        if ch in "<([":
            depth += 1
        elif ch in ">)]":
            depth -= 1
        elif ch == "," and depth == 0:
            commas += 1
    return commas + 1


def scan_file_functions(path: Path) -> list[tuple[int, int, int, str]]:
    lines = path.read_text(encoding="utf-8", errors="replace").splitlines()
    results: list[tuple[int, int, int, str]] = []
    fn_depth = 0
    start: int | None = None
    sig = ""
    sig_params = 0
    sig_buf: list[str] = []
    for i, line in enumerate(lines, 1):
        s = line.strip()
        if s.startswith("//"):
            continue
        clean = re.sub(r"//.*", "", line)
        opens = clean.count("{")
        closes = clean.count("}")
        if fn_depth == 0:
            if s and not s.startswith("#"):
                sig_buf.append(s)
                if len(sig_buf) > 18:
                    sig_buf.pop(0)
            if s.startswith("namespace") and opens:
                sig_buf.clear()
                continue
            if opens and not s.startswith(("struct ", "class ", "enum ", "if", "for", "while", "switch", "else")):
                joined = " ".join(sig_buf).split("{")[0].strip()
                start = i
                sig = (lines[i - 2].strip() + " " + s) if "(" not in s and i >= 2 else s
                sig_params = count_signature_params(joined) if "(" in joined else 0
                fn_depth = opens - closes
                sig_buf.clear()
                if fn_depth <= 0:
                    start = None
                    fn_depth = 0
        else:
            fn_depth += opens - closes
            if fn_depth <= 0:
                if start is not None:
                    results.append((i - start + 1, start, sig_params, sig[:80]))
                fn_depth = 0
                start = None
    return results


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="Check DDD C++ modularity and boundary hygiene")
    ap.add_argument("--root", default=".", help="Repository root")
    ap.add_argument("--max-func-lines", type=int, default=75, help="Hard cap on function length")
    ap.add_argument("--warn-func-lines", type=int, default=70, help="Soft warning threshold")
    ap.add_argument("--max-file-lines", type=int, default=600, help="Hard cap on file length")
    ap.add_argument("--max-params", type=int, default=7, help="Hard cap on function parameter count")
    ap.add_argument("--warn-params", type=int, default=7, help="Soft warning on parameter count")
    args = ap.parse_args(argv)

    root = Path(args.root).resolve()
    roots = [
        root / "src" / "core",
        root / "src" / "audio",
        root / "src" / "adapters",
        root / "src" / "firmware" / "rza1_oled",
    ]
    files: list[Path] = []
    for r in roots:
        if r.exists():
            files.extend(sorted(p for p in r.rglob("*") if p.suffix in (".hpp", ".cpp", ".c")))

    errors: list[str] = []
    warnings: list[str] = []
    max_fn = (0, "", 0, "")
    max_params_seen = (0, "", 0, "")

    for f in files:
        rel = f.relative_to(root).as_posix()
        text = f.read_text(encoding="utf-8", errors="replace")
        line_count = len(text.splitlines())
        if rel.startswith("src/firmware/"):
            if FORBIDDEN_FIRMWARE_RE.search(text):
                errors.append(f"FORBIDDEN_SYMBOL in {rel}")
        elif not rel.startswith("src/adapters/dsp/") and FORBIDDEN_CORE_RE.search(text):
            errors.append(f"FORBIDDEN_SYMBOL in {rel}")
        stripped = strip_comments_and_strings(text)
        if FORBIDDEN_GOTO_RE.search(stripped):
            errors.append(f"FORBIDDEN_GOTO in {rel}")
        if FORBIDDEN_RAW_ALLOC_RE.search(stripped):
            errors.append(f"FORBIDDEN_RAW_ALLOC in {rel}")
        if line_count > args.max_file_lines:
            errors.append(f"FILE_TOO_LARGE: {rel} ({line_count} > {args.max_file_lines} lines)")
        if f.suffix in (".cpp", ".c"):
            for length, start, nparams, sig in scan_file_functions(f):
                if length > max_fn[0]:
                    max_fn = (length, rel, start, sig)
                if nparams > max_params_seen[0]:
                    max_params_seen = (nparams, rel, start, sig)
                if length > args.max_func_lines:
                    errors.append(f"FUNC_TOO_LONG: {rel}:{start} ({length} > {args.max_func_lines} lines) {sig}")
                elif length > args.warn_func_lines:
                    warnings.append(f"WARN_FUNC_LEN: {rel}:{start} ({length} lines) {sig}")
                if nparams > args.max_params:
                    errors.append(f"TOO_MANY_PARAMS: {rel}:{start} ({nparams} > {args.max_params} params) {sig}")
                elif nparams > args.warn_params:
                    warnings.append(f"WARN_PARAMS: {rel}:{start} ({nparams} params) {sig}")

    print(f"Scanned {len(files)} C/C++ files across src/core, src/audio, src/adapters, src/firmware/rza1_oled.")
    print(f"Longest function: {max_fn[0]} lines ({max_fn[1]}:{max_fn[2]})")
    print(f"Max function params: {max_params_seen[0]} ({max_params_seen[1]}:{max_params_seen[2]})")
    if warnings:
        print(f"Soft warnings: {len(warnings)}")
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
