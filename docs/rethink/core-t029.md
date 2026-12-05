# T029: Semantic UI/Gesture Adapters (OLED & Numeric) and First ARMv7-A/QEMU Integration Spike

Status: **integrated** on `rethink/core-first` (satisfies `CORE-001`, `CORE-003`, `CORE-006`, `CORE-012`, `CORE-029`).

## What was built

- `src/adapters/ui/` (`deluge_ui_adapter`, depends only on `deluge_core`, zero legacy GUI/OLED/PIC globals):
  - `semantic_ui.hpp`, `semantic_ui.cpp`:
    - `ClipGridViewState`: owns zoom (`ticksPerCol`), scroll (`scrollTicks`), vertical pitch offset (`basePitch`), `crossScreenEnabled`, `heldHeadPad`, and `selectedNote` strictly inside the UI adapter — zero display or selection state enters `src/core` Composition aggregates.
    - `SemanticGestureInterpreter`: translates 16x8 grid pad and dedicated audition pad events into `ToggleStepHeadAction`, `ShortenNoteTailAction`, `ExtendHeldNoteAction`, and `AuditionPitchAction`. Enforces `CORE-003` (holding start pad + pressing later pad extends a single head+tail note; pressing an occupied tail shortens it) and `CORE-012` (step pad selection/entry auditions **only while stopped**; dedicated audition column works while stopped **or running**).
    - `renderClipGridView(...)`: produces `PadGridViewModel` distinguishing `Empty`, `NoteHead`, `NoteTail`, `SustainedDrone`, and `playheadCol`.
    - `renderOledDisplay(...)` (Official 4.1 OLED semantic model) and `renderNumericDisplay(...)` (Official 4.0 4-char 7-segment model including decimal-dot latching probability indicator and `nOFm` iteration display).
- `tests/core/ui_adapter_test.cpp`: covers `CORE-001`, `CORE-003`, `CORE-012`, and `CORE-029` OLED/Numeric view models.
- `tests/core/integration_spike.cpp` (`CoreIntegrationSpike`): full end-to-end vertical spike (Official 4.1.4 XML import -> Semantic UI OLED/Numeric/Grid -> `RtClipPlayer` -> `SampleClock` -> `LegacyFixedPointVoiceEngine` Q31 DSP over 100 x 128-frame steady-state blocks) with measured memory & wall-clock telemetry.

## Measured ARMv7-A Memory Footprint & QEMU Telemetry

- **ARMv7-A Cortex-A9/NEON (`libdeluge_core.a`, 11 translation units, `arm-linux-gnueabihf-size`)**:
  - Release (`-O3`): `.text = 138,250 B`, `.data = 64 B`, `.bss = 0 B`, **Total = 138,314 B (~135.1 KiB, ~4.4% of RZ/A1L 3 MiB SRAM)**
  - MinSizeRel (`-Os`): `.text = 81,695 B`, `.data = 160 B`, `.bss = 0 B`, **Total = 81,855 B (~79.9 KiB, ~2.6% of RZ/A1L 3 MiB SRAM)**
  - Zero `.bss` bytes confirms no mutable global/static state in `src/core`.
- **ARMv7-A object sizes (32-bit EABI)**: `sizeof(RtClipPlayer) = 624 B`, `sizeof(LegacyFixedPointVoiceEngine) = 104 B`, `sizeof(ClipGridViewState) = 28 B`.
- **`qemu-arm` wall-clock telemetry (`CoreIntegrationSpike`, 100 x 128 frames @ 44.1 kHz, 2,902.49 us/block audio budget)**:
  - Observed under QEMU user-mode emulation: `min = 26.55 us`, `avg = 58.61 us`, `max = 1,564.7 us` per 128-frame block.
  - **Hardware-unverified**: QEMU user-mode wall-clock timing is functional telemetry only and does **not** certify bare-metal RZ/A1L cycle timing, cache/DMA behavior, or ISR deadline guarantees.

## Verification record

- `deluge-rethink:local` (GCC 14.2.0, C++23):
  - 64-bit Debug: **16/16 CTest entries passed** (exit 0)
  - 32-bit Debug (`-m32`): **16/16 CTest entries passed** (exit 0)
  - 64-bit ASan + UBSan + LSan (`detect_leaks=1`): **16/16 CTest entries passed** (exit 0)
- `deluge-rethink-arm:local` (`arm-linux-gnueabihf-g++-14` 14.2.0 + `qemu-arm` 8.2.2):
  - Release `-O3` & MinSizeRel `-Os` ARMv7-A cross-compile: **PASS** (exit 0)
  - `qemu-arm` execution: **16/16 CTest entries passed** (exit 0), including `CoreIntegrationSpike`.
- Legacy firmware DBT v22 configure remains honestly `blocked` on missing bare-metal `arm-none-eabi-g++` toolchain.
