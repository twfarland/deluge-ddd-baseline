# T026: Explicit `src/audio` Interfaces and Legacy Q31 DSP Voice Adapter

Status: **integrated** on `rethink/core-first` (satisfies `CORE-026` + `CORE-027`).

## What was built

- `src/audio/` (`deluge_audio`, depends only on `deluge_core`, zero legacy headers):
  - `patch.hpp`, `patch.cpp`: checked immutable `PatchDefinition` (`Waveform`, `EnvelopeSpec`, `FilterSpec`, `masterGain`) and `PatchOverride` / `applyPatchOverride(...)` implementing ADR A023 clip-level patch overrides without mutating the Track base patch.
  - `voice_engine.hpp`: explicit `VoiceEngine` interface rendering into caller-owned buffers (`std::span<float>`) with explicit `EngineError` and `RenderBlockResult`, zero global service/clock/device access.
- `src/adapters/dsp/` (`deluge_dsp_adapter`, isolates legacy `src/deluge/util/fixedpoint.h` via `SYSTEM PRIVATE` include):
  - `legacy_voice_engine.hpp`, `legacy_voice_engine.cpp`: `translateImportedPatch(...)` and `LegacyFixedPointVoiceEngine` implementing `deluge::audio::VoiceEngine` + direct Q31 `renderBlockQ31(...)`.
  - Bridges real legacy Q31 fixed-point math (`q31_t`, `multiply_32x32_rshift32`, `multiply_32x32_rshift32_rounded`, `q31_from_float`, `q31_to_float`, `add_saturate`, `subtract_saturate`, `signed_saturate`) — compiling to hardware ARM `smmul`/`smmulr`/`qadd`/`qsub` on ARMv7-A and exact portable C++ on x86_64/x86_32 — driving a 32-bit phase-accumulator oscillator (Sine/Saw/Square/Triangle), Q31 linear ADSR, and 2x-oversampled Q31 State-Variable Filter with per-voice state (zero global `blendBuffer`).
  - Fixed-capacity pre-allocated voice pool and staging buffer: steady-state `renderBlock` and `renderBlockQ31` perform **0 dynamic heap allocations** (verified by `allocation_observer::Scope(1)` in `CoreAllocationTests`) and preserve complete engine state atomically on error.
- `tests/core/dsp_test.cpp`, `tests/core/dsp_allocation_test.cpp`, `tests/core/dsp_play.cpp` (`CoreDspPlay`):
  - End-to-end offline vertical slice: imports `song_official_414.xml` -> applies ADR A023 clip override -> schedules via `RtClipPlayer` -> maps via `SampleClock` -> renders 22,050 frames (1 full beat at 120 BPM / 44.1 kHz) through `LegacyFixedPointVoiceEngine` in both unsplit and 256-frame partitioned RT blocks, verifying bit-for-bit Q31 hash equality (`fnv1aQ31=0x4ea8ef4ec4f56361`, `peak=0.131822`, `rms=0.0441586`).

## Verification record

- `deluge-rethink:local` (GCC 14.2.0, C++23, `-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Werror`):
  - 64-bit Debug: **15/15 CTest entries passed** (exit 0); `CoreDspPlay` `fnv1aQ31=0x4ea8ef4ec4f56361`
  - 32-bit Debug (`-m32`): **15/15 CTest entries passed** (exit 0); `CoreDspPlay` `fnv1aQ31=0x4ea8ef4ec4f56361`
  - 64-bit ASan + UBSan + LSan (`detect_leaks=1`): **15/15 CTest entries passed** (exit 0)
- `deluge-rethink-arm:local` (`arm-linux-gnueabihf-g++-14` 14.2.0 + `qemu-arm` 8.2.2):
  - Release `-O3` & MinSizeRel `-Os` ARMv7-A Cortex-A9/NEON cross-compile: **PASS** (exit 0)
  - `qemu-arm` execution: **15/15 CTest entries passed** (exit 0), including `CoreDspPlay` and `CoreAllocationTests`.
- **Hardware-unverified**: offline host/QEMU proof only; no hardware DMA, SSI audio-out, or physical ISR timing claim.
