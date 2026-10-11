"""Portable-core boundary and host build gates; independent of worker test helpers."""

import json
from pathlib import Path
import re
import subprocess

CPPUTEST_REVISION = "eccbc2190c672e598c1dd2bf5e4295f5ba27aad1"
STANDARD_HEADERS = set("algorithm array bit cassert climits cmath compare concepts cstddef cstdint exception expected initializer_list iterator limits memory new numeric optional span stdexcept string string_view tuple type_traits utility variant vector".split())
SOURCE_SUFFIXES = {".h", ".hpp", ".cpp", ".cc", ".cxx", ".c"}


def within(path, directory):
    return path.resolve().is_relative_to(directory.resolve())


def check_boundary(root):
    core = root / "src/core"
    if not (core / "CMakeLists.txt").is_file() or not (root / "tests/core/CMakeLists.txt").is_file():
        raise ValueError("missing standalone core/test CMake target")
    sources = [p for p in core.rglob("*") if p.suffix in SOURCE_SUFFIXES]
    if not sources:
        raise ValueError("portable core has no C++ source/header files")
    for path in sources:
        if path.is_symlink() or not within(path, core):
            raise ValueError(f"core source escapes boundary: {path}")
        text = re.sub(r"/\*.*?\*/|//[^\n]*", "", path.read_text(encoding="utf-8"), flags=re.DOTALL)
        if re.search(r"\b(?:ModelStack|currentSong|audioEngine|f_open|f_read|f_write|f_close)\b", text):
            raise ValueError(f"legacy/global discovery in core: {path}")
        for directive in re.findall(r"(?m)^\s*#\s*include\s+([^\n]+)", text):
            match = re.fullmatch(r'[<"]([^>"\n]+)[>"]\s*', directive)
            if not match:
                raise ValueError(f"dynamic/unrecognized include in core: {path}")
            name = match[1]
            if name in STANDARD_HEADERS:
                continue
            candidates = (path.parent / name, core / name, core / "include" / name, root / "src" / name)
            if not any(p.is_file() and not p.is_symlink() and within(p, core) for p in candidates):
                raise ValueError(f"non-core/nonapproved standard include: {path}: {name}")


def validate_compile_sources(root, build, commands, bits):
    if not isinstance(commands, list) or not commands:
        raise ValueError("empty compile database")
    allowed = (root / "src/core", root / "tests/core", build / "_deps/cpputest-src", build / "_deps/cpputest-build")
    test_sources = 0
    for entry in commands:
        path = Path(entry["file"])
        if not path.is_absolute():
            path = Path(entry["directory"]) / path
        if not any(within(path, directory) for directory in allowed):
            raise ValueError(f"unexpected compiled dependency: {path}")
        if f"-m{bits}" not in entry.get("command", " ".join(entry.get("arguments", []))).split():
            raise ValueError(f"architecture flag missing for {path}")
        test_sources += within(path, root / "tests/core")
    if not test_sources:
        raise ValueError("no independent core test source compiled")


def validate_registration(data, demo=False, extra_tests=()):
    tests = data.get("tests") if isinstance(data, dict) else None
    if not isinstance(tests, list) or not all(isinstance(item, dict) and isinstance(item.get("name"), str) for item in tests):
        raise ValueError("invalid core test registration")
    names = [item["name"] for item in tests]
    required = ({"CoreTests", "CoreEditPlay"} if demo else {"CoreTests"}) | set(extra_tests)
    if not required.issubset(names) or len(names) != len(set(names)):
        raise ValueError("missing/duplicate core test/demo registration")


def run(argv, root):
    print("CORE GATE:", json.dumps(argv), flush=True)
    subprocess.run(argv, cwd=root, check=True)


def gate(root, ledger="core-t003.md", demo=False, extra_tests=()):
    check_boundary(root)
    cmake = (root / "tests/core/CMakeLists.txt").read_text(encoding="utf-8")
    if "https://github.com/cpputest/cpputest.git" not in cmake or not re.search(r"GIT_TAG\s+" + CPPUTEST_REVISION + r"\b", cmake):
        raise ValueError("standalone core tests must reuse the existing pinned CppUTest revision")
    changed = subprocess.check_output(["git", "diff", "HEAD^", "HEAD", "--name-only"], cwd=root, text=True).splitlines()
    if any(not name.startswith(("src/core/", "tests/core/", "docs/rethink/")) for name in changed):
        raise ValueError("initial core task changed legacy/harness files")
    for bits in (64, 32):
        build = root / f"build-rethink-core-{bits}"
        # The independent candidate is freshly cloned; a fresh build is required.
        if build.exists():
            import shutil
            shutil.rmtree(build)
        run(["cmake", "-S", "tests/core", "-B", str(build), "-G", "Ninja",
             "-DCMAKE_C_COMPILER=gcc-14", "-DCMAKE_CXX_COMPILER=g++-14",
             "-DCMAKE_BUILD_TYPE=Debug", "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON",
             f"-DCMAKE_C_FLAGS=-m{bits}", f"-DCMAKE_CXX_FLAGS=-m{bits}"], root)
        run(["cmake", "--build", str(build), "-j", "2"], root)
        validate_compile_sources(root, build, json.loads((build / "compile_commands.json").read_text()), bits)
        data = json.loads(subprocess.check_output(["ctest", "--test-dir", str(build), "--show-only=json-v1"], cwd=root, text=True))
        validate_registration(data, demo, extra_tests)
        run(["ctest", "--test-dir", str(build), "--no-tests=error", "--verbose"], root)
    if not (root / "docs/rethink" / ledger).is_file():
        raise ValueError("missing core model/invariants/result ledger")
    print("Portable boundary and native/32-bit test builds passed; review judges invariants and test adequacy.", flush=True)
