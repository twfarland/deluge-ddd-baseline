# T028: Arranger Timeline, MIDI/MPE/CV Adapter Contracts, and Audio-Clip Media Boundary

Status: **integrated** on `rethink/core-first` (satisfies `CORE-013` and `CORE-028`).

## What was built

- `src/core/arranger.hpp`, `src/core/arranger.cpp` (compiled into `deluge_core`):
  - `ArrangementRegion` & `Arrangement`: validated per-track non-overlapping timeline regions with checked overflow and duplicate-ID rejection.
  - `TransportModeController` (`CORE-013`): enforces exclusive `PlaybackDomainMode::Session` vs `PlaybackDomainMode::Arranger` completely independent of `UiViewMode` (`SessionView`, `ArrangerView`, `ClipView`) while running; stopped start resolves playback mode from view/entry context; explicit scheduled transitions (`scheduleTransition` / `commitTransitionIfDue`) reject past ticks.
  - `scheduleArrangementWindow(...)`: deterministic Arranger timeline scheduler mapping timeline windows to active regions and emitting clean release `EventKind::Off` events at region end boundaries.
- `src/core/media_boundary.hpp`:
  - Separates immutable authored `AudioClipRegion` (`ClipId`, `AssetId`, `trimStart`, `trimLength`, `looping`, `timeStretch`) and `SampleAssetMetadata` from media cache / capture contracts (`SampleFrameReader`, `AudioCaptureSink`) with zero filesystem/SD/FatFs discovery in `src/core`.
- `src/adapters/io/` (`deluge_io_adapters`, zero hardware/UART/USB/DAC globals):
  - `midi_cv_adapters.hpp`, `midi_cv_adapters.cpp`:
    - `MidiMpeAdapter`: deterministic Standard MIDI and MPE (explicit master + member channel range with round-robin active-voice channel allocation/release) consumer over `TrackTimedEvent` with atomic error rollback, plus deterministic 24-PPQN MIDI Clock pulse generator (`emitClockPulses`).
    - `CvGateAdapter`: deterministic 1V/Oct millivolt CV + Gate consumer with monophonic last-note priority legato return and explicit `CvCalibration`.
- `tests/core/arranger_io_test.cpp`: covers `CORE-013` view/mode independence and scheduled transitions, arrangement overlap rejection and region-end voice releases, MIDI/MPE/Clock/CV recording fixtures, and `InMemoryMediaAdapter` capture/trim/read separation.

## Verification record

- `deluge-rethink:local` (GCC 14.2.0, C++23):
  - 64-bit Debug: **15/15 CTest entries passed** (exit 0)
  - 32-bit Debug (`-m32`): **15/15 CTest entries passed** (exit 0)
  - 64-bit ASan + UBSan + LSan (`detect_leaks=1`): **15/15 CTest entries passed** (exit 0)
- `deluge-rethink-arm:local` (`arm-linux-gnueabihf-g++-14` 14.2.0 + `qemu-arm` 8.2.2):
  - Release `-O3` & MinSizeRel `-Os` ARMv7-A cross-compile: **PASS** (exit 0)
  - `qemu-arm` execution: **15/15 CTest entries passed** (exit 0)
- **Hardware-unverified**: host and QEMU deterministic trace verification only; no physical MIDI UART, USB-MIDI, DAC/CV voltage, or SD-card DMA hardware testing.
