#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Build and EXECUTE a real bare-metal arm-none-eabi Cortex-A9 ELF on qemu-system-arm (-M vexpress-a9)!
set -euo pipefail

ROOT="${1:-/workspace}"
echo "=== Bare-Metal QEMU System Toolchain ==="
arm-none-eabi-g++ --version | head -n 1
qemu-system-arm --version | head -n 1

mkdir -p /tmp/qemu-bm-proj
cat > /tmp/qemu-bm-proj/CMakeLists.txt <<EOF
cmake_minimum_required(VERSION 3.24)
project(DelugeBareMetalQemu LANGUAGES CXX ASM)
add_subdirectory("${ROOT}/src/core" core)
add_subdirectory("${ROOT}/src/audio" audio)
add_subdirectory("${ROOT}/src/adapters/persistence" persistence)
add_subdirectory("${ROOT}/src/adapters/io" io_adapters)
add_subdirectory("${ROOT}/src/adapters/ui" ui_adapter)
add_subdirectory("${ROOT}/src/adapters/media" media_adapter)
add_subdirectory("${ROOT}/src/adapters/platform" platform_adapter)

add_executable(deluge_vexpress_a9.elf
  "${ROOT}/src/adapters/platform/qemu_vexpress_a9_boot.S"
  "${ROOT}/src/adapters/platform/qemu_vexpress_a9_main.cpp")
target_compile_features(deluge_vexpress_a9.elf PRIVATE cxx_std_23)
set_target_properties(deluge_vexpress_a9.elf PROPERTIES CXX_EXTENSIONS OFF)
target_link_libraries(deluge_vexpress_a9.elf PRIVATE deluge_platform)
target_link_options(deluge_vexpress_a9.elf PRIVATE
  --specs=nosys.specs
  -nostartfiles
  -Wl,--gc-sections
  -T "${ROOT}/src/adapters/platform/qemu_vexpress_a9.ld")
EOF

echo "=== 1. Configure & Build Bare-Metal Cortex-A9 Executable (-Os) ==="
cmake -S /tmp/qemu-bm-proj -B /tmp/qemu-bm-build -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$ROOT/src/core/toolchain-arm-none-eabi.cmake" \
  -DCMAKE_BUILD_TYPE=MinSizeRel
cmake --build /tmp/qemu-bm-build -j 2

echo "=== 2. Execute Bare-Metal Cortex-A9 ELF on qemu-system-arm (-M vexpress-a9, zero OS) ==="
timeout 30s qemu-system-arm \
  -M vexpress-a9 \
  -m 128M \
  -nographic \
  -monitor none \
  -semihosting-config enable=on,target=native \
  -kernel /tmp/qemu-bm-build/deluge_vexpress_a9.elf | tee /tmp/qemu-bm.out

grep -q "BAREMETAL_QEMU_CORTEX_A9_PASSED" /tmp/qemu-bm.out
echo "QEMU_BAREMETAL_EXECUTION_VERIFIED"
