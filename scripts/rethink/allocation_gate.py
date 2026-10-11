"""Trusted selected-fixture allocation evidence and native ASan/UBSan/LSan gates."""

import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

from core_gate import validate_compile_sources, validate_registration

OPERATIONS = set("clip-create edit-notes undo redo repeat-plan conditions activate schedule bounded-schedule stop restart publish prepare prepared-copy adopt snapshot state batch".split())
TARGETS = ("CoreTests", "CoreEditPlay", "CoreLiveEditPlay", "CoreBoundedPlay", "CoreHandoffPlay", "CoreAllocationTests")
SAN_FLAGS = ("-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-fno-omit-frame-pointer")
PROBE = r'''#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
__attribute__((noinline)) void leak() { void* p = std::malloc(128); asm volatile("" : : "r"(p) : "memory"); }
int main(int argc, char** argv) {
    if (argc > 1 && !std::strcmp(argv[1], "uaf")) { auto* p = new int(7); delete p; std::printf("%d\n", *p); }
    if (argc > 1 && !std::strcmp(argv[1], "ub")) { volatile int a = INT_MAX, b = 1; std::printf("%d\n", a + b); }
    if (argc > 1 && !std::strcmp(argv[1], "leak")) { leak(); return 0; }
    auto* p = new int(7); int v = *p; delete p; std::printf("sanitizer-control-%d\n", v); return v != 7;
}
'''


def validate_fault_reports(text, extra_operations=()):
    reports = [json.loads(value) for value in re.findall(r"ALLOCATION_SWEEP (\{[^\n]+\})", text)]
    seen = set()
    for item in reports:
        if not isinstance(item, dict):
            raise ValueError("invalid allocation report object")
        name = item.get("operation")
        if not isinstance(name, str) or name in seen:
            raise ValueError("invalid/duplicate allocation operation")
        seen.add(name)
        count = item.get("allocations")
        if type(count) is not int or count <= 0:
            raise ValueError("allocation fixture did not observe positive allocations")
        if type(item.get("failures")) is not int or item["failures"] != count:
            raise ValueError("allocation fixture skipped observed failure points")
        if not all(item.get(key) is True for key in ("unchanged", "balanced", "sentinel")):
            raise ValueError("missing allocation preservation/balance/success evidence")
    required = OPERATIONS | set(extra_operations)
    if required - seen:
        raise ValueError(f"missing allocation operations: {sorted(required - seen)}")
    return reports


def validate_sanitizer_flags(commands):
    if not commands:
        raise ValueError("missing sanitizer compile commands")
    for item in commands:
        words = item.get("command", " ".join(item.get("arguments", []))).split()
        if not set(SAN_FLAGS).issubset(words):
            raise ValueError("sanitizer instrumentation missing from compile command")
        if any(word.startswith("-fno-sanitize=") for word in words):
            raise ValueError("sanitizer instrumentation explicitly disabled")


def validate_probe(mode, code, text):
    if mode == "control":
        if code != 0 or "sanitizer-control-7" not in text:
            raise ValueError("sanitizer benign control failed")
    else:
        marker = {"uaf": "AddressSanitizer: heap-use-after-free", "ub": "runtime error: signed integer overflow",
                  "leak": "LeakSanitizer: detected memory leaks"}[mode]
        if code == 0 or marker not in text:
            raise ValueError(f"sanitizer did not diagnose {mode} positive control")


def command(argv, root, env=None):
    print("ALLOCATION GATE:", json.dumps([str(x) for x in argv]), flush=True)
    result = subprocess.run(argv, cwd=root, env=env, capture_output=True, text=True, timeout=300)
    print(result.stdout, end="", flush=True)
    print(result.stderr, end="", flush=True)
    return result


def checked(argv, root, env=None):
    result = command(argv, root, env)
    if result.returncode:
        raise ValueError(f"allocation/sanitizer command failed: {result.returncode}")
    return result.stdout


def gate(root, extra_targets=(), extra_operations=()):
    targets = (*TARGETS, *extra_targets)
    if len(targets) != len(set(targets)):
        raise ValueError("duplicate trusted sanitizer targets")
    for bits in (64, 32):
        path = root / f"build-rethink-core-{bits}/Testing/Temporary/LastTest.log"
        reports = validate_fault_reports(path.read_text(encoding="utf-8"), extra_operations)
        print(f"Observed allocation sweeps validated for ordinary ABI {bits}: {len(reports)} fixtures", flush=True)
    env = {**os.environ, "ASAN_OPTIONS": "detect_leaks=1:halt_on_error=1",
           "UBSAN_OPTIONS": "halt_on_error=1:print_stacktrace=1", "LSAN_OPTIONS": "exitcode=23"}
    env.pop("LD_PRELOAD", None)
    with tempfile.TemporaryDirectory() as directory:
        source, binary = Path(directory) / "probe.cpp", Path(directory) / "probe"
        source.write_text(PROBE, encoding="utf-8")
        checked(["g++-14", "-m64", "-std=c++23", "-g", *SAN_FLAGS, str(source), "-o", str(binary)], root)
        for mode in ("control", "uaf", "ub", "leak"):
            result = command([str(binary), mode], root, env)
            validate_probe(mode, result.returncode, result.stdout + result.stderr)
            print(f"Sanitizer {mode} control validated; exit {result.returncode}", flush=True)
    build = root / "build-rethink-core-sanitized-64"
    if build.exists():
        shutil.rmtree(build)
    flags = "-m64 " + " ".join(SAN_FLAGS)
    checked(["cmake", "-S", "tests/core", "-B", str(build), "-G", "Ninja", "-DCMAKE_C_COMPILER=gcc-14",
             "-DCMAKE_CXX_COMPILER=g++-14", "-DCMAKE_BUILD_TYPE=Debug", "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON",
             "-DCMAKE_C_FLAGS=" + flags, "-DCMAKE_CXX_FLAGS=" + flags,
             "-DCMAKE_EXE_LINKER_FLAGS=" + " ".join(SAN_FLAGS)], root)
    checked(["cmake", "--build", str(build), "-j", "2"], root)
    commands = json.loads((build / "compile_commands.json").read_text())
    validate_compile_sources(root, build, commands, 64)
    validate_sanitizer_flags(commands)
    registration = json.loads(checked(["ctest", "--test-dir", str(build), "--show-only=json-v1"], root))
    validate_registration(registration, demo=True, extra_tests=targets)
    # Direct trusted commands/environment avoid candidate CTest environment overrides.
    for name in targets:
        dynamic = checked(["readelf", "-d", str(build / name)], root)
        if "libasan.so" not in dynamic or "libubsan.so" not in dynamic:
            raise ValueError(f"sanitizer runtimes not linked: {name}")
        output = checked([str(build / name), *(["-v"] if name in {"CoreTests", "CoreAllocationTests"} else [])], root, env)
        if name == "CoreAllocationTests":
            validate_fault_reports(output, extra_operations)
    print("Native ASan/UBSan/LSan and selected allocation sweeps passed; no exhaustive coverage or device/RT proof.", flush=True)
