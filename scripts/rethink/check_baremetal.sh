#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# T043 reproducible bare-metal arm-none-eabi (Cortex-A9/NEON + newlib) build & RZ/A1L ELF link verification.
set -euo pipefail

ROOT="${1:-/workspace}"
echo "=== Bare-Metal Toolchain ==="
arm-none-eabi-g++ --version | head -n 1

mkdir -p /tmp/bm-proj
cat > /tmp/bm-proj/CMakeLists.txt <<EOF
cmake_minimum_required(VERSION 3.24)
project(DelugeBareMetalCheck LANGUAGES CXX)
add_subdirectory("${ROOT}/src/core" core)
add_subdirectory("${ROOT}/src/audio" audio)
add_subdirectory("${ROOT}/src/adapters/persistence" persistence)
add_subdirectory("${ROOT}/src/adapters/io" io_adapters)
add_subdirectory("${ROOT}/src/adapters/ui" ui_adapter)
add_subdirectory("${ROOT}/src/adapters/media" media_adapter)
add_subdirectory("${ROOT}/src/adapters/platform" platform_adapter)

add_executable(deluge_ddd_baremetal.elf "${ROOT}/src/adapters/platform/rza1_entry.cpp")
target_compile_features(deluge_ddd_baremetal.elf PRIVATE cxx_std_23)
set_target_properties(deluge_ddd_baremetal.elf PROPERTIES CXX_EXTENSIONS OFF)
target_link_libraries(deluge_ddd_baremetal.elf PRIVATE deluge_platform)
target_link_options(deluge_ddd_baremetal.elf PRIVATE
  --specs=nosys.specs
  -Wl,--gc-sections
  -T "${ROOT}/src/adapters/platform/rza1_baremetal_check.ld"
  -Wl,-Map=/tmp/bm-build/deluge_ddd_baremetal.map)
EOF

echo "=== 1. Bare-Metal MinSizeRel (-Os) Configure & Build ==="
cmake -S /tmp/bm-proj -B /tmp/bm-build -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$ROOT/src/core/toolchain-arm-none-eabi.cmake" \
  -DCMAKE_BUILD_TYPE=MinSizeRel
cmake --build /tmp/bm-build -j 2

echo "=== 2. Bare-Metal ELF Verification & RZ/A1L Memory Budget ==="
arm-none-eabi-readelf -h /tmp/bm-build/deluge_ddd_baremetal.elf | grep -E "Class:|Machine:|Flags:"
arm-none-eabi-readelf -A /tmp/bm-build/deluge_ddd_baremetal.elf | grep -E "Tag_CPU_name|Tag_FP_arch|Tag_Advanced_SIMD_arch|Tag_ABI_VFP_args"
arm-none-eabi-size -B /tmp/bm-build/deluge_ddd_baremetal.elf
arm-none-eabi-size -A /tmp/bm-build/deluge_ddd_baremetal.elf | grep -E "^section|^\.(text|rodata|data|bss|ARM|init_array|heap|stack)|^Total"

echo "=== 3. Per-Library Bare-Metal Object Totals (-Os) ==="
for libdir in core audio persistence io_adapters ui_adapter media_adapter platform_adapter; do
  echo "--- $libdir ---"
  arm-none-eabi-size -t /tmp/bm-build/$libdir/CMakeFiles/*.dir/*.obj | tail -n 1
done

echo "BAREMETAL_ELF_PASSED"
