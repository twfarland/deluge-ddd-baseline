#!/usr/bin/env python3
"""Trusted deterministic gates, mounted read-only outside the worker checkout."""

import argparse
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile


EXPECTED_BASELINE_TESTS = {
    "MemoryManagerTests", "SmallPointerTests", "object_pool_spec", "rainfall_spec",
    "semver_spec", "starfield_spec", "string_spec", "tracking_allocator_spec", "UnitTests",
}


def validate_test_registration(data):
    tests = data.get("tests") if isinstance(data, dict) else None
    if not isinstance(tests, list) or not all(isinstance(x, dict) and isinstance(x.get("name"), str) for x in tests):
        raise ValueError("invalid CTest registration evidence")
    names = [x["name"] for x in tests]
    missing = EXPECTED_BASELINE_TESTS - set(names)
    if missing or len(names) != len(set(names)):
        raise ValueError(f"missing/duplicate legacy CTest entries: {sorted(missing)}")


def command(argv, root):
    print("GATE:", json.dumps(argv), flush=True)
    subprocess.run(argv, cwd=root, check=True)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("profile", choices=["preflight", "commission", "baseline", "research", "core-model", "core-edit", "core-play", "core-conditions", "core-cross-screen", "core-publication", "core-bounded-play", "core-handoff", "core-faults", "core-reposition", "core-resumption", "core-codec", "core-sample-clock", "core-synthesis", "batch-commission"])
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
        binary = Path(directory) / "probe"
        for bits in (64, 32):
            source.write_text('#include <print>\n#include <cerrno>\n'
                              f'static_assert(sizeof(void*) * 8 == {bits});\n'
                              f'int main(){{std::println("cpp23-{bits}-ok"); return EINVAL == 0;}}\n', encoding="utf-8")
            command(["g++-14", f"-m{bits}", "-std=c++23", str(source), "-o", str(binary)], root)
            output = subprocess.check_output([str(binary)], text=True).strip()
            if output != f"cpp23-{bits}-ok":
                raise ValueError(f"{bits}-bit C++23 probe output mismatch")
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
        registration = subprocess.check_output(
            ["ctest", "--test-dir", "build-rethink-host", "--show-only=json-v1"], cwd=root, text=True)
        validate_test_registration(json.loads(registration))
        command(["ctest", "--test-dir", "build-rethink-host", "--no-tests=error", "--output-on-failure"], root)
        if not (plan / "baseline-t001.md").is_file():
            raise ValueError("missing broader baseline result ledger")
    elif args.profile in {"core-sample-clock", "core-synthesis"}:
        from core_gate import gate
        from allocation_gate import gate as allocation_gate
        targets = ("CoreRepositionPlay", "CoreResumePlay", "CoreCodecPlay", "CoreSampleClockPlay")
        operations = ("reposition", "resume", "encode-clip", "decode-clip", "map-events")
        if args.profile == "core-synthesis":
            targets += ("CoreRenderPlay",)
            operations += ("render-block",)
        gate(root, "core-t021.md" if args.profile == "core-synthesis" else "core-t020.md", demo=True,
             extra_tests=("CoreLiveEditPlay", "CoreBoundedPlay", "CoreHandoffPlay", "CoreAllocationTests", *targets))
        allocation_gate(root, extra_targets=targets, extra_operations=operations)
    elif args.profile in {"core-model", "core-edit", "core-play", "core-conditions", "core-cross-screen", "core-publication", "core-bounded-play", "core-handoff", "core-faults", "core-reposition", "core-resumption", "core-codec"}:
        from core_gate import gate
        ledgers = {"core-model": "core-t003.md", "core-edit": "core-t004.md", "core-play": "core-t005.md", "core-conditions": "core-t006.md", "core-cross-screen": "core-t007.md", "core-publication": "core-t013.md", "core-bounded-play": "core-t014.md", "core-handoff": "core-t015.md", "core-faults": "core-t016.md", "core-reposition": "core-t017.md", "core-resumption": "core-t018.md", "core-codec": "core-t019.md"}
        gate(root, ledgers[args.profile], demo=args.profile in {"core-play", "core-conditions", "core-cross-screen", "core-publication", "core-bounded-play", "core-handoff", "core-faults", "core-reposition", "core-resumption", "core-codec"},
             extra_tests=("CoreLiveEditPlay", "CoreBoundedPlay", "CoreHandoffPlay", "CoreAllocationTests", "CoreRepositionPlay", "CoreResumePlay", "CoreCodecPlay") if args.profile == "core-codec" else
                         ("CoreLiveEditPlay", "CoreBoundedPlay", "CoreHandoffPlay", "CoreAllocationTests", "CoreRepositionPlay", "CoreResumePlay") if args.profile == "core-resumption" else
                         ("CoreLiveEditPlay", "CoreBoundedPlay", "CoreHandoffPlay", "CoreAllocationTests", "CoreRepositionPlay") if args.profile == "core-reposition" else
                         ("CoreLiveEditPlay", "CoreBoundedPlay", "CoreHandoffPlay", "CoreAllocationTests") if args.profile == "core-faults" else
                         ("CoreLiveEditPlay", "CoreBoundedPlay", "CoreHandoffPlay") if args.profile == "core-handoff" else
                         ("CoreLiveEditPlay", "CoreBoundedPlay") if args.profile == "core-bounded-play" else
                         ("CoreLiveEditPlay",) if args.profile == "core-publication" else ())
        if args.profile in {"core-faults", "core-reposition", "core-resumption", "core-codec"}:
            from allocation_gate import gate as allocation_gate
            allocation_gate(root, extra_targets=("CoreRepositionPlay", "CoreResumePlay", "CoreCodecPlay") if args.profile == "core-codec" else
                            ("CoreRepositionPlay", "CoreResumePlay") if args.profile == "core-resumption" else
                            ("CoreRepositionPlay",) if args.profile == "core-reposition" else (),
                            extra_operations=("reposition", "resume", "encode-clip", "decode-clip") if args.profile == "core-codec" else
                            ("reposition", "resume") if args.profile == "core-resumption" else
                            ("reposition",) if args.profile == "core-reposition" else ())
    elif args.profile == "batch-commission":
        from batch_gate import gate
        gate(root)
    elif args.profile == "research":
        from research import digest, validate_contracts, validate_inputs
        inputs = root / ".agent-context/research"
        validate_inputs(inputs)
        contracts = json.loads((plan / "sequencing-contracts.json").read_text(encoding="utf-8"))
        validate_contracts(contracts)
        if contracts.get("input_manifest_sha256") != digest(inputs / "manifest.json"):
            raise ValueError("research contracts do not identify the supplied input manifest")
        report = plan / "sequencing-research.md"
        if not report.is_file() or report.stat().st_size < 1000:
            raise ValueError("missing substantive sequencing research report")
        changed = subprocess.check_output(["git", "diff", "HEAD^", "HEAD", "--name-only"], cwd=root, text=True).splitlines()
        allowed = {f"docs/rethink/{name}" for name in ("sequencing-research.md", "sequencing-contracts.json", "behavior.md", "sources.md", "architecture.md", "README.md")}
        if not set(changed).issubset(allowed):
            raise ValueError("source-research task changed files outside its documentation boundary")
        print("Research structure/provenance checked; musical interpretations require independent review.", flush=True)
    print("GATES PASSED; hardware not validated", flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
