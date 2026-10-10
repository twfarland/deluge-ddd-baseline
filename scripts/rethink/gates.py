#!/usr/bin/env python3
"""Trusted deterministic gates, mounted read-only outside the worker checkout."""

import argparse
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile


def command(argv, root):
    print("GATE:", json.dumps(argv), flush=True)
    subprocess.run(argv, cwd=root, check=True)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("profile", choices=["preflight", "commission", "baseline"])
    parser.add_argument("--root", type=Path, required=True)
    args = parser.parse_args()
    root = args.root.resolve()
    # Import the trusted checker, but validate the candidate's documents.
    from check_plan import validate_links, validate_queue
    plan = root / "docs/rethink"
    data = json.loads((plan / "tasks.json").read_text(encoding="utf-8"))
    scenarios = set(re.findall(r"\| (CORE-\d{3}) \|", (plan / "behavior.md").read_text(encoding="utf-8")))
    errors = validate_queue(data, scenarios) + validate_links(root, list(plan.glob("*.md")))
    if errors:
        raise ValueError("; ".join(errors))
    with tempfile.TemporaryDirectory() as directory:
        source = Path(directory) / "probe.cpp"
        source.write_text('#include <print>\nint main(){std::println("cpp23-ok");}\n', encoding="utf-8")
        binary = Path(directory) / "probe"
        command(["g++-14", "-std=c++23", str(source), "-o", str(binary)], root)
        output = subprocess.check_output([str(binary)], text=True).strip()
        if output != "cpp23-ok":
            raise ValueError("C++23 probe output mismatch")
    if args.profile == "commission":
        ledger = json.loads((plan / "baseline_environment.json").read_text(encoding="utf-8"))
        for name in ("platform", "compiler", "cmake", "ninja", "pi", "checks", "limitations"):
            if name not in ledger or not isinstance(ledger[name], (str, list, dict)):
                raise ValueError(f"missing/invalid environment evidence: {name}")
        if not isinstance(ledger["checks"], list) or not ledger["checks"]:
            raise ValueError("environment checks cannot be empty")
        for check in ledger["checks"]:
            if not isinstance(check, dict) or check.get("status") not in {"passed", "failed", "not-run", "blocked"}:
                raise ValueError("invalid check status")
            if not check.get("command") or not check.get("evidence"):
                raise ValueError("check needs command and evidence")
    elif args.profile == "baseline":
        for path in (root / "tests/spec/CMakeLists.txt", root / "tests/qemu/spec/CMakeLists.txt"):
            text = path.read_text(encoding="utf-8")
            if "refs/heads/main" in text or not re.search(r"URL_HASH\s+SHA256=[0-9a-f]{64}|GIT_TAG\s+[0-9a-f]{40}", text):
                raise ValueError(f"CppSpec dependency not immutably pinned: {path}")
        command(["cmake", "-S", "tests", "-B", "build-rethink-host", "-G", "Ninja",
                 "-DCMAKE_C_COMPILER=gcc-14", "-DCMAKE_CXX_COMPILER=g++-14"], root)
        command(["cmake", "--build", "build-rethink-host", "-j", "2"], root)
        command(["ctest", "--test-dir", "build-rethink-host", "--output-on-failure"], root)
        if not (plan / "baseline.md").is_file():
            raise ValueError("missing broader baseline result ledger")
    print("GATES PASSED; hardware not validated", flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
