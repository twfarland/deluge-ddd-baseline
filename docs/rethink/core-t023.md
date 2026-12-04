# T023: Zero-Allocation Steady-State RT Step Boundary

Status: **integrated** on `rethink/core-first` (satisfies `CORE-024` under ADR A022).

## What was built

- `src/core/rt_step.hpp` & `src/core/rt_step.cpp` (`deluge::core::rt`):
  - `RtClipPlayer`: fixed-capacity steady-state real-time clip player. Non-RT setup (`create`, `fromPlayer`) pre-allocates `nextOnsets_`, `stagedNextOnsets_`, `sounding_`, `stagedSounding_`, and per-tick condition scratch buffers once. Steady-state `scheduleInto` performs **0 dynamic heap allocations**, commits via O(1) vector swap, and leaves player state untouched on any error.
  - `mapSampleEventsInto`: stack-only, zero-allocation rational sample-time event mapping into a caller-owned `std::span<SampleEvent>`.
  - `RtRenderer`: fixed-capacity steady-state mono sine/ADSR renderer. Non-RT `create` pre-allocates voice and radix-index scratch once. Steady-state `renderInto` writes mono float PCM directly into a caller-owned `std::span<float>` with **0 dynamic heap allocations** and atomic error preservation.
  - `stepAudioBlock`: combined steady-state RT step (`scheduleInto` -> `mapSampleEventsInto` -> `renderInto`) over caller-owned `RtStepBuffers`, rolling back `RtClipPlayer` atomically with 0 allocations if mapping or rendering fails downstream.
- `tests/core/rt_step_test.cpp`: equivalence tests against the host functional pipeline (`ClipPlayer::scheduleBounded` + `mapSampleEvents` + `renderBlock`) across partitioned windows with finite notes, sustained drones, exclusive/latched probabilities, and iteration conditions; cross-stage atomic rollback tests; empty window and `fromPlayer` reposition adoption tests.
- `tests/core/rt_allocation_test.cpp`: isolated `allocation_observer::Scope(1)` verification proving **0 observed dynamic heap allocations** (`observed == 0`, `hit == false`, `liveBefore == liveAfter`) across multi-block steady-state execution and forced rollback paths.
- `tests/core/rt_play.cpp`: self-checking `CoreRtPlay` executable & CTest entry.

## Remaining non-RT boundaries (explicit)

- `RtClipPlayer::create`, `RtClipPlayer::fromPlayer`, `RtClipPlayer::snapshot`, and `RtRenderer::create` are explicitly **non-RT setup/publication** operations that allocate fixed-capacity storage once before entering the audio loop.
- Live clip editing, publication (`publishClip`), repositioning (`repositionClip`), and resumption (`resumeClip`) remain non-RT host/shell operations whose resulting `ClipPlayer` can be adopted via `fromPlayer` at a safe boundary.
- **Hardware-unverified**: host and `qemu-arm` zero-allocation proofs do not certify RZ/A1 ISR latency, cache-line contention, or DMA timing.

## Verification record

- `deluge-rethink:local` (Ubuntu 24.04, GCC 14.2.0, C++23, `-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Werror`):
  - 64-bit Debug: **12/12 CTest entries passed** (exit 0)
  - 32-bit Debug (`-m32`): **12/12 CTest entries passed** (exit 0)
  - 64-bit ASan + UBSan + LSan (`detect_leaks=1`): **12/12 CTest entries passed** (exit 0)
- `deluge-rethink-arm:local` (`arm-linux-gnueabihf-g++-14` 14.2.0 + `qemu-arm` 8.2.2, `scripts/rethink/check_arm.sh`):
  - Release `-O3` & MinSizeRel `-Os` ARMv7-A Cortex-A9/NEON cross-compile: **PASS** (exit 0)
  - `qemu-arm` execution: **12/12 CTest entries passed** (exit 0), including `CoreAllocationTests` and `CoreRtPlay`.
