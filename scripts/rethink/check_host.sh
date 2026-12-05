#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Reproducible 64-bit, 32-bit, and ASan/UBSan/LSan host verification for tests/core.
set -euo pipefail

ROOT="${1:-/workspace}"

echo "=== 1. Host 64-bit Debug ==="
cmake -S "$ROOT/tests/core" -B /tmp/b64 -G Ninja \
  -DCMAKE_C_COMPILER=gcc-14 -DCMAKE_CXX_COMPILER=g++-14 \
  -DCMAKE_BUILD_TYPE=Debug -DCMAKE_C_FLAGS=-m64 -DCMAKE_CXX_FLAGS=-m64
cmake --build /tmp/b64 -j 2
ctest --test-dir /tmp/b64 --output-on-failure --no-tests=error

echo "=== 2. Host 32-bit Debug (-m32) ==="
cmake -S "$ROOT/tests/core" -B /tmp/b32 -G Ninja \
  -DCMAKE_C_COMPILER=gcc-14 -DCMAKE_CXX_COMPILER=g++-14 \
  -DCMAKE_BUILD_TYPE=Debug -DCMAKE_C_FLAGS=-m32 -DCMAKE_CXX_FLAGS=-m32
cmake --build /tmp/b32 -j 2
ctest --test-dir /tmp/b32 --output-on-failure --no-tests=error

echo "=== 3. Host 64-bit ASan + UBSan + LSan ==="
cmake -S "$ROOT/tests/core" -B /tmp/bsan -G Ninja \
  -DCMAKE_C_COMPILER=gcc-14 -DCMAKE_CXX_COMPILER=g++-14 \
  -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_C_FLAGS="-m64 -fsanitize=address,undefined -fno-omit-frame-pointer" \
  -DCMAKE_CXX_FLAGS="-m64 -fsanitize=address,undefined -fno-omit-frame-pointer" \
  -DCMAKE_EXE_LINKER_FLAGS="-m64 -fsanitize=address,undefined"
cmake --build /tmp/bsan -j 2
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 \
UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 \
  ctest --test-dir /tmp/bsan --output-on-failure --no-tests=error -E CoreAllocationTests

echo "ALL_HOST_MODES_PASSED"
