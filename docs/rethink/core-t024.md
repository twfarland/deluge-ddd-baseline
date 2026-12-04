# T024: Multi-Track Project, Independent Kit Row Loops, and Section Launch

Status: **integrated** on `rethink/core-first` (satisfies `CORE-009` independent row loops, `CORE-013` view-vs-playback independence, `CORE-024` zero-allocation RT contract, and `CORE-025`).

## What was built

- `src/core/project.hpp` & `src/core/project.cpp` (`deluge::core`):
  - Checked identifiers: `TrackId`, `DrumRowId`, and `SectionId` (`0..11`, matching official Deluge 4.x 12 color-coded sections).
  - `KitRow` & `KitClip`: each `KitRow` owns its own independent `TickDuration loopLength`, trigger `Pitch`, and validated `Note` set. `KitClip` enforces unique `DrumRowId`s and globally unique `NoteId`s across rows.
  - Explicit `ClipDefinition = std::variant<SynthClip, KitClip>` (no boolean-flag polymorphism) and `Track` (`TrackKind::Synth` / `TrackKind::Kit`) enforcing homogeneous clip membership.
  - `Section` and `Project` aggregates enforcing globally unique `TrackId`/`ClipId`/`SectionId` and at most one clip per `Track` within any `Section`.
  - Reversible project-level clip editing (`replaceProjectClip`, `undoProjectChange`, `redoProjectChange`) with stale-snapshot rejection.
  - `RtProjectScheduler`: pre-allocates one `RtClipPlayer` per `SynthClip` and per independent `KitRow` during non-RT `create()`. Each `KitRow` schedules against its own `loopLength` and per-row N-of-M `Iteration` repeat index.
  - P013/CORE-013 view-vs-playback independence: `navigateView` never alters `playbackMode` or `activeSection`; `startFromStopped` enters `PlaybackMode::Arranger` iff `viewMode == ArrangerView`; explicit `requestSectionLaunch` overrides `playbackMode` to `Session` at `launchTick` even while `viewMode == ArrangerView`, releasing leaving voices (including drones) cleanly while keeping shared clips running.
- `src/core/rt_step.hpp` & `src/core/rt_step.cpp`:
  - Added zero-allocation `RtClipPlayer::stopInto` and `RtClipPlayer::activateInPlace` to support steady-state section transitions without heap allocation.
- `tests/core/project_test.cpp`: aggregate validation, independent 8-tick/6-tick Kit row loops with 2-of-2 N-of-M iteration, P013 view-vs-playback independence and section launch voice release, and reversible edit/undo/redo tests.
- `tests/core/project_allocation_test.cpp`: isolated `allocation_observer::Scope(1)` test proving **0 observed dynamic heap allocations** across `startFromStopped`, `navigateView`, `requestSectionLaunch`, and multi-block `stepInto` spanning a section switch.
- `tests/core/project_play.cpp`: self-checking `CoreProjectPlay` executable & CTest entry.

## Verification record

- `deluge-rethink:local` (GCC 14.2.0, C++23, `-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Werror`):
  - 64-bit Debug: **13/13 CTest entries passed** (exit 0)
  - 32-bit Debug (`-m32`): **13/13 CTest entries passed** (exit 0)
  - 64-bit ASan + UBSan + LSan (`detect_leaks=1`): **13/13 CTest entries passed** (exit 0)
- `deluge-rethink-arm:local` (`arm-linux-gnueabihf-g++-14` 14.2.0 + `qemu-arm` 8.2.2):
  - Release `-O3` & MinSizeRel `-Os` ARMv7-A Cortex-A9/NEON cross-compile: **PASS** (exit 0)
  - `qemu-arm` execution: **13/13 CTest entries passed** (exit 0).
- Zero legacy headers, `ModelStack`, or `currentSong` in `src/core`.
- **Hardware-unverified**: host and QEMU results do not certify hardware ISR timing.
