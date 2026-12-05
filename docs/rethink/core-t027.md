# T027: Original Clip Shift, Automation, Euclidean Generation, Scales, and Arpeggiator

Status: **integrated** on `rethink/core-first` (satisfies `CORE-005`, `CORE-010`, `CORE-011`).

## What was built

- `src/core/musical_tools.hpp`, `src/core/musical_tools.cpp` (compiled into `deluge_core` with strict C++23 `-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Werror`, zero legacy includes, zero globals/RNG):
  - **Horizontal clip shift/wrap (`CORE-005`)**: `shiftClipHorizontal(const Clip&, std::int64_t stepTicks)` wraps `FiniteGate` note onsets modulo `clip.loopLength()` by zoom-dependent caller-supplied step ticks while preserving exact `NoteId`, finite gate tails (including wrapped tails across the loop boundary), velocities, and conditions. `SustainedLoop` (full-loop drone) notes remain at invariant `onset == 0`. Returns reversible `ClipShiftChangeSet`.
  - **Authored automation lanes & reversible region edits (`CORE-010`)**: `AutomationLane`, `deleteAutomationRegion`, `copyAutomationRegion`, `pasteAutomationRegion`, and `shiftAutomationLane`. Explicitly rejects `AutomationParamId::StutterRate` via `isAutomatableParam(...)` / `MusicalToolError::NonAutomatableParameter` (rejecting community stutter automation parity per official 4.x `CORE-010`).
  - **Euclidean row generator (`CORE-011`)**: `generateEuclideanPattern(EuclideanSpec{steps, events, rotation})` and `generateEuclideanRowClip(...)` supporting independent per-row lengths, event counts, and rotation.
  - **Original scales (Official 4.x presets)**: `Scale`, `scaleIntervals`, `isPitchInScale`, `quantizePitchToScale`, `scaleDegreeToPitch` (Major, Minor, Dorian, Phrygian, Lydian, Mixolydian, Locrian, Pentatonic Minor/Major, Chromatic).
  - **Original arpeggiator (Official 4.x modes)**: `ArpMode` (`Off`, `Up`, `Down`, `Both`, `Random`), `ArpConfig`, `generateArpSequence(...)` with explicit caller-owned `randomTickets` for `ArpMode::Random` (zero global RNG).
- `tests/core/musical_tools_test.cpp`: source-linked unit and metamorphic tests (round-trip shift reversibility, full-loop rotation identity, stutter automation rejection, reversible copy/paste/delete/shift, tresillo `E(8,3,0)` & rotation identity, scale quantization, and deterministic arpeggiator modes + ticket shortage rejection).

## Verification record

- `deluge-rethink:local` (GCC 14.2.0, C++23):
  - 64-bit Debug: **15/15 CTest entries passed** (exit 0)
  - 32-bit Debug (`-m32`): **15/15 CTest entries passed** (exit 0)
  - 64-bit ASan + UBSan + LSan (`detect_leaks=1`): **15/15 CTest entries passed** (exit 0)
- `deluge-rethink-arm:local` (`arm-linux-gnueabihf-g++-14` 14.2.0 + `qemu-arm` 8.2.2):
  - Release `-O3` & MinSizeRel `-Os` ARMv7-A cross-compile: **PASS** (exit 0)
  - `qemu-arm` execution: **15/15 CTest entries passed** (exit 0)
- **Hardware-unverified**: host and QEMU verification only.
