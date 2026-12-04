#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# T022 reproducible ARMv7-A (Cortex-A9 / NEON) cross-compile, footprint, and QEMU verification.
set -euo pipefail

ROOT="${1:-/workspace}"
echo "=== Toolchain ==="
arm-linux-gnueabihf-g++-14 --version | head -n 1
qemu-arm --version | head -n 1

echo "=== 1. Cross-compile src/core (Release -O3) ==="
cmake -S "$ROOT/src/core" -B /tmp/arm-core-release -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$ROOT/src/core/toolchain-armv7a.cmake" \
  -DCMAKE_BUILD_TYPE=Release
cmake --build /tmp/arm-core-release -j 2
arm-linux-gnueabihf-readelf -h /tmp/arm-core-release/CMakeFiles/deluge_core.dir/composition.cpp.o | grep -E "Class:|Machine:|Flags:"
arm-linux-gnueabihf-readelf -A /tmp/arm-core-release/CMakeFiles/deluge_core.dir/composition.cpp.o | grep -E "Tag_CPU_name|Tag_FP_arch|Tag_Advanced_SIMD_arch|Tag_ABI_VFP_args"
echo "--- Section sizes (Release) ---"
arm-linux-gnueabihf-size -t /tmp/arm-core-release/CMakeFiles/deluge_core.dir/*.o

echo "=== 2. Cross-compile src/core (MinSizeRel -Os) ==="
cmake -S "$ROOT/src/core" -B /tmp/arm-core-minsizerel -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$ROOT/src/core/toolchain-armv7a.cmake" \
  -DCMAKE_BUILD_TYPE=MinSizeRel
cmake --build /tmp/arm-core-minsizerel -j 2
echo "--- Section sizes (MinSizeRel) ---"
arm-linux-gnueabihf-size -t /tmp/arm-core-minsizerel/CMakeFiles/deluge_core.dir/*.o

echo "=== 3. Cross-compile tests/core (Release) and execute under qemu-arm ==="
cmake -S "$ROOT/tests/core" -B /tmp/arm-tests -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$ROOT/src/core/toolchain-armv7a.cmake" \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_CROSSCOMPILING_EMULATOR="qemu-arm;-L;/usr/arm-linux-gnueabihf"
cmake --build /tmp/arm-tests -j 2
ctest --test-dir /tmp/arm-tests --output-on-failure --no-tests=error

echo "=== 4. Legacy firmware DBT check (expected blocked without DBT v22) ==="
if cmake -S "$ROOT" -B /tmp/fw-debug -G "Ninja Multi-Config" -DCMAKE_CONFIGURATION_TYPES=Debug >/tmp/fw-debug.log 2>&1; then
  echo "LEGACY_FIRMWARE_CONFIGURE: PASS"
else
  echo "LEGACY_FIRMWARE_CONFIGURE: BLOCKED (exit $?)"
  grep -iE "compiler|toolchain|not found|error" /tmp/fw-debug.log | head -n 8 || true
fi
