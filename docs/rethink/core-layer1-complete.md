# Layer 1 Completion Ledger (`T030`–`T033`)

Layer 1 (`src/core` — portable, zero-legacy C++23 musical domain core) is complete across **33/33** tasks (`T001`–`T033`, `100.0%`) on `rethink/core-first`.

## Tasks closed in this completion pass

1. **`T030` — Exact clip length multiplication (`CORE-009` / `P009` & `P009-S`)**
   - [src/core/multiply.hpp](../../src/core/multiply.hpp), [src/core/multiply.cpp](../../src/core/multiply.cpp)
   - `factor == 1` identity for all conditions (including conditional sustains); `factor > 1` exact congruence reduction `(k*r + j) % M == N - 1` for finite `Iteration(N, M)`, verified trace-equivalent across all 35 `(N, M)` pairs at `k = 2, 3, 4` over 24 loops; `Always` `SustainedLoop` extension without retrigger; `P009-S` atomic rejection of conditional sustains; `P006` `CrossScreenScope` normalization and single-transaction `undo`/`redo`.
2. **`T031` — Zero-allocation `Section::maxRepeats` auto-advance, track/row mute, and `stopInto`**
   - [src/core/project.hpp](../../src/core/project.hpp), [src/core/project.cpp](../../src/core/project.cpp)
   - Precomputed section cycle lengths, automatic transition at `sectionOrigin + maxRepeats * cycleLength` (overridden by explicit `requestSectionLaunch`), zero-allocation `setTrackMuteInto` / `setDrumRowMuteInto` with immediate `Off` release (P004), zero-allocation `stopInto`, and complete atomic rollback on `EventLimit` verified with `0` observed allocations via `allocation_observer::Scope(1)`.
3. **`T032` — Track/Clip/KitRow parameter inheritance and bounded live recording**
   - [src/core/parameter_scope.hpp](../../src/core/parameter_scope.hpp), [src/core/parameter_scope.cpp](../../src/core/parameter_scope.cpp): pure `ParameterTable`, reversible `ParameterChangeSet`, and strict `DrumRow > Clip > Track` resolution.
   - [src/core/recording.hpp](../../src/core/recording.hpp), [src/core/recording.cpp](../../src/core/recording.cpp): bounded `LiveRecorder` with optional grid quantization modulo `loopLength`, duration clamping, atomic `flushHeldNotes`, and single-undo `commitToClip`.
4. **`T033` — Canonical bounded native `Project` v1 codec (`DPRJ`)**
   - [src/core/project_codec.hpp](../../src/core/project_codec.hpp), [src/core/project_codec.cpp](../../src/core/project_codec.cpp)
   - Fixed little-endian widths, finite byte/track/clip/row/note/section limits enforced before allocation, embedded canonical `DCLP` v1 clip payloads, checked factory reconstruction, trailing-byte rejection, and exhaustive prefix-truncation tests.

## Executed Verification Evidence

| Check | Environment | Result |
|---|---|---|
| `scripts/rethink/check_host.sh` — 64-bit Debug | `deluge-rethink:local` (GCC 14.2.0, `-Werror`) | **PASS** (`16/16` CTest, exit `0`) |
| `scripts/rethink/check_host.sh` — 32-bit Debug (`-m32`) | `deluge-rethink:local` (GCC 14.2.0, `-Werror`) | **PASS** (`16/16` CTest, exit `0`) |
| `scripts/rethink/check_host.sh` — 64-bit ASan+UBSan+LSan | `deluge-rethink:local` (GCC 14.2.0) | **PASS** (`15/15` CTest `-E CoreAllocationTests`, exit `0`) |
| `scripts/rethink/check_arm.sh` — ARMv7-A Cortex-A9/NEON (`-O3`/`-Os`) + `qemu-arm` | `deluge-rethink-arm:local` (`arm-linux-gnueabihf-g++-14` 14.2.0, `qemu-arm` 8.2.2) | **PASS** (`16/16` CTest, exit `0`; `libdeluge_core.a` = `102.5 KiB` `-Os` / `168.5 KiB` `-O3`, `0 B` `.bss`) |
| `python scripts/rethink/check_plan.py` | Windows host | **PASS** (`33 tasks, 33 scenario specifications`, exit `0`) |
| `python -m unittest discover -s scripts/rethink -p "test_*.py"` | Windows host | **PASS** (`110/110`, exit `0`) |
| Legacy boundary scan (`src/core/*`, `src/audio/*`) | Windows host | **0** matches for `deluge/`, `ModelStack`, `currentSong`, `FatFs`, `RZA1` |
| Legacy DBT v22 firmware configure | `deluge-rethink-arm:local` | **BLOCKED** (exit `1`, missing `arm-none-eabi-g++`) |

Bare-metal RZ/A1L linking and physical hardware timing remain `hardware-unverified`.
