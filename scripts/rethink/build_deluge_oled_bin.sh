#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Build and audit the Shift-bootable RZ/A1L OLED firmware image (deluge-ddd-oled.bin)
# using arm-none-eabi-gcc/g++ (Cortex-A9 + NEON hard-float).
#
# Verifies:
#   1. Clean link of DDD Layers 1-4 + minimal RZ/A1L BSP + FatFs (zero legacy Song/ModelStack).
#   2. Deluge Shift-boot bootloader header at exact byte offsets:
#        [0x20..0x23] code_start   in [0x20020000, 0x202F8000)
#        [0x24..0x27] code_end     > code_start and <= 0x202F8000
#        [0x28..0x2B] code_execute == code_start
#        [0x2C..0x47] ".BootLoad_ValidProgramTest.\0"
#   3. Zero forbidden legacy symbols (ModelStack, currentSong, legacy Song::/Sound::).
#   4. Copies verified deluge-ddd-oled.bin + .elf + .map to <out-dir> (default: <src>/build-oled).

set -euo pipefail

SRC_DIR="${1:-/workspace}"
OUT_DIR="${2:-${SRC_DIR}/build-oled}"
BUILD_DIR="/tmp/build-rza1-oled"

rm -rf "${BUILD_DIR}"
mkdir -p "${BUILD_DIR}"

echo "=== Configuring Shift-Bootable RZ/A1L OLED Firmware (arm-none-eabi Cortex-A9 + NEON) ==="
cmake -S "${SRC_DIR}/src/firmware/rza1_oled" -B "${BUILD_DIR}" -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE="${SRC_DIR}/src/core/toolchain-arm-none-eabi.cmake" \
    -DCMAKE_BUILD_TYPE=Release

echo "=== Building deluge-ddd-oled.elf & deluge-ddd-oled.bin ==="
cmake --build "${BUILD_DIR}"

ELF_PATH="${BUILD_DIR}/deluge-ddd-oled.elf"
BIN_PATH="${BUILD_DIR}/deluge-ddd-oled.bin"
MAP_PATH="${BUILD_DIR}/deluge-ddd-oled.map"

echo ""
echo "=== ELF Section Sizes ==="
arm-none-eabi-size "${ELF_PATH}"

echo ""
echo "=== Auditing Deluge Bootloader Header & Zero Legacy Symbols ==="
python3 - "${BIN_PATH}" "${ELF_PATH}" <<'PY'
import pathlib, struct, subprocess, sys

bin_path = pathlib.Path(sys.argv[1])
elf_path = pathlib.Path(sys.argv[2])
data = bin_path.read_bytes()

if len(data) < 0x50:
    raise SystemExit(f"ERROR: .bin too small ({len(data)} bytes)")

code_start, code_end, code_execute = struct.unpack_from("<III", data, 0x20)
magic = data[0x2C:0x2C + 28]
expected_magic = b".BootLoad_ValidProgramTest.\x00"

print(f"BIN size:     {len(data):,} bytes ({len(data)/1024.0:.1f} KiB)")
print(f"code_start:   0x{code_start:08X}")
print(f"code_end:     0x{code_end:08X} (span: {code_end - code_start:,} bytes)")
print(f"code_execute: 0x{code_execute:08X}")
print(f"magic @0x2C:  {magic!r}")

assert magic == expected_magic, f"Bootloader magic mismatch at 0x2C: {magic!r}"
assert 0x20020000 <= code_start < 0x202F8000, f"code_start out of RZ/A1L SRAM range: 0x{code_start:08X}"
assert code_execute == code_start, f"code_execute (0x{code_execute:08X}) != code_start (0x{code_start:08X})"
assert code_start < code_end <= 0x202F8000, f"code_end out of SRAM budget: 0x{code_end:08X}"
assert len(data) <= (code_end - code_start), f"BIN size ({len(data)}) exceeds code_end-code_start ({code_end - code_start})"

nm_out = subprocess.check_output(["arm-none-eabi-nm", "-C", str(elf_path)], text=True, errors="replace")
forbidden = ["ModelStack", "currentSong", "preLoadedSong", "AudioEngine::", "StorageManager::"]
hits = [tok for tok in forbidden if tok in nm_out]
assert not hits, f"Forbidden legacy symbols linked into OLED firmware: {hits}"
print("Legacy symbol audit: 0 forbidden symbols found.")
print("DELUGE_OLED_BIN_VERIFIED")
PY

if [ -w "$(dirname "${OUT_DIR}")" ] || [ -w "${OUT_DIR}" ]; then
    mkdir -p "${OUT_DIR}"
    cp -f "${BIN_PATH}" "${OUT_DIR}/deluge-ddd-oled.bin"
    cp -f "${ELF_PATH}" "${OUT_DIR}/deluge-ddd-oled.elf"
    cp -f "${MAP_PATH}" "${OUT_DIR}/deluge-ddd-oled.map"
    echo "Copied verified artifacts to ${OUT_DIR}/"
fi
