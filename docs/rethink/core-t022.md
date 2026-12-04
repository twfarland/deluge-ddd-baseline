# T022 — ARMv7-A (Cortex-A9 / NEON) cross-compilation, footprint, and QEMU baseline

Executed on base revision `52d3d7f3` (`T021` integrated) using [toolchain-armv7a.cmake](../../src/core/toolchain-armv7a.cmake), [Dockerfile.arm](../../scripts/rethink/Dockerfile.arm), and [check_arm.sh](../../scripts/rethink/check_arm.sh) inside container `deluge-rethink-arm:local` (Ubuntu 24.04, `arm-linux-gnueabihf-g++-14` 14.2.0, `qemu-arm` 8.2.2).

## Exact command & result

```sh
docker run --rm -v "C:/Users/OEM/dev/DelugeFirmware:/workspace:ro" \
  deluge-rethink-arm:local \
  bash -c "sed 's/\r$//' /workspace/scripts/rethink/check_arm.sh | bash -s /workspace"
```

- **Exit status:** `0`
- **Target ABI verified (`arm-linux-gnueabihf-readelf -h -A`):**
  - `Class: ELF32`, `Machine: ARM`, `Flags: 0x5000000, Version5 EABI`
  - `Tag_CPU_name: "7-A"`, `Tag_FP_arch: VFPv3`, `Tag_Advanced_SIMD_arch: NEONv1`, `Tag_ABI_VFP_args: VFP registers`
- **Compiler flags:** `-mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard` plus `src/core/CMakeLists.txt` strict flags (`-std=c++23 -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Werror`, zero legacy includes).

## Object-size and static-footprint report (`libdeluge_core.a`)

### Release (`-O3`)

| Object | `.text` (B) | `.data` (B) | `.bss` (B) | Total (B) |
|---|---:|---:|---:|---:|
| `composition.cpp.o` | 829 | 0 | 0 | 829 |
| `sample_clock.cpp.o` | 1,114 | 0 | 0 | 1,114 |
| `handoff.cpp.o` | 6,134 | 0 | 0 | 6,134 |
| `codec.cpp.o` | 6,152 | 0 | 0 | 6,152 |
| `synthesis.cpp.o` | 6,262 | 0 | 0 | 6,262 |
| `editing.cpp.o` | 8,063 | 32 | 0 | 8,095 |
| `performance.cpp.o` | 28,305 | 0 | 0 | 28,305 |
| **Total** | **56,859** | **32** | **0** | **56,891 (~55.6 KiB)** |

### MinSizeRel (`-Os`)

| Object | `.text` (B) | `.data` (B) | `.bss` (B) | Total (B) |
|---|---:|---:|---:|---:|
| `composition.cpp.o` | 781 | 0 | 0 | 781 |
| `sample_clock.cpp.o` | 955 | 0 | 0 | 955 |
| `handoff.cpp.o` | 2,510 | 32 | 0 | 2,542 |
| `codec.cpp.o` | 2,746 | 32 | 0 | 2,778 |
| `synthesis.cpp.o` | 4,285 | 0 | 0 | 4,285 |
| `editing.cpp.o` | 5,016 | 32 | 0 | 5,048 |
| `performance.cpp.o` | 16,542 | 32 | 0 | 16,574 |
| **Total** | **32,835** | **128** | **0** | **32,963 (~32.2 KiB)** |

Notes:
- **Zero `.bss` (0 bytes)** in both configurations confirms no mutable global/static state in `src/core`.
- Against the RZ/A1L's 3 MiB on-chip SRAM, `libdeluge_core.a` represents ~1.1% (`-Os`) to ~1.8% (`-O3`) before C++ runtime/libstdc++ and adapter code.

## ARMv7-A QEMU user-mode execution (`tests/core`, Release)

- `ctest --test-dir /tmp/arm-tests --output-on-failure --no-tests=error` via `qemu-arm -L /usr/arm-linux-gnueabihf`:
  - **11/11 passed (0 failed)** in `1.47s`: `CoreTests`, `CoreEditPlay`, `CoreLiveEditPlay`, `CoreBoundedPlay`, `CoreHandoffPlay`, `CoreAllocationTests`, `CoreRepositionPlay`, `CoreResumePlay`, `CoreCodecPlay`, `CoreSampleClockPlay`, `CoreRenderPlay`.

## Legacy firmware DBT v22 status

- `cmake -S /workspace -B /tmp/fw-debug -G "Ninja Multi-Config" -DCMAKE_CONFIGURATION_TYPES=Debug`: **blocked (exit 1)**.
- Exact failure: missing `/workspace/./toolchain/v22/linux-x86_64/arm-none-eabi-gcc/bin/arm-none-eabi-g++`.
- Remediation: fetch/install the DBT v22 bare-metal `arm-none-eabi-gcc` toolchain (outside `src/core` scope; not required for portable core/ARMv7-A validation).

## Limitations

- `arm-linux-gnueabihf` + `qemu-arm` proves ARMv7-A Cortex-A9/NEON compilation, ABI correctness, static footprint, and functional execution under Linux user-mode emulation.
- It does **not** prove bare-metal RZ/A1L linking, `newlib`/`arm-none-eabi` C++ runtime size, hardware ISR/DMA timing, or physical device behavior (`hardware-unverified`).
