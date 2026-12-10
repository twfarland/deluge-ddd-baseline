# Official 4.1.4 OLED Feature Parity Matrix & Low-Level BSP Tidy-Up Plan

Target baseline: **Official Synthstrom Deluge Firmware 4.1.4 (OLED Edition)** per the 338-page *Deluge Guidebook (4.1 OLED Edition)* (see [sources.md](sources.md) and [scope.md](scope.md)).
Community-only additions (DX7, granular/warbler, automation/velocity/session-grid/performance views, macros, horizontal menus, MIDI follow, SysEx file transfer) remain **explicitly out of scope**.

## Status Legend

- **Wired on HW**: Implemented in DDD layers AND connected to physical RZ/A1L hardware controls/DMA in `src/firmware/rza1_oled/` (hardware timing still `hardware-unverified` until physical Deluge test).
- **Core + Tests Only**: Implemented and verified in `src/core`/`src/audio`/`src/adapters` on PC + ARMv7-A/QEMU, not yet wired to physical Deluge buttons/menus/hardware I/O.
- **Partial**: Subset of Official 4.1.4 behavior implemented; specific gaps listed.
- **Missing**: Not yet implemented.

---

## Part 1 — Official 4.1 OLED Guidebook Chapter-by-Chapter Parity Matrix

| Ch | Official 4.1 Guidebook Area | Current Status | What Exists Today | Remaining Gaps to Reach Official 4.1.4 Parity |
|---:|---|---|---|---|
| **1–2** | **Overview & Basic Operation** (Power, SD, 16×8 Pad Grid, Views, Navigation, File Mgmt) | **Partial** | Shift-boot OLED `.bin`, SD mount & `/DELUGE_DDD/` sandbox, `/SONGS` browser, pad grid RGB streaming, encoders, Play/Load/Save/Back/Shift buttons | On-device New Song / New Clip / Delete / Rename, battery & charging LED/OLED status, scrolling/zooming pad grid (`X`/`Y` scroll + zoom), full button LED feedback matrix |
| **3** | **Sequencing** (Step entry, Note length/drone, Velocity, Polyrhythm, Probability, Iteration, Cross-screen, Multiply, Euclidean, Swing, Scales, Undo/Redo) | **Core + Tests Only** | All core sequencing rules (`CORE-001`..`CORE-032`) implemented & tested in `src/core/`: step edit, drone sustain, linked/latched probability, 35 N-of-M iterations, cross-screen capture, multiply, Euclidean, undo/redo | Wire `SemanticGestureInterpreter` + pad editing/scroll/zoom/velocity/length/probability/undo to `rza1_oled_main.cpp`; add **Scale Mode**, **Keyboard View**, and **Swing** (`swingAmount` / `swingInterval`) to `src/core` + XML |
| **4** | **Synthesizers** (Subtractive, 2-op FM, Wavetable, Osc Sync, Ring Mod, Unison, Portamento, Arpeggiator, Patch Menus) | **Partial** | `SubtractiveVoiceEngine` (2 osc + noise, 2 ADSR, 2 LFO, LP/HP/BP SVF, mod matrix), `OriginalFmVoiceEngine` (2-op FM), `WavetableVoiceEngine`, live filter cutoff/res | Add **Oscillator Sync**, **Ring Modulator**, **Unison (num/detune)**, **Portamento**, **LPF 12dB/24dB/Drive + HPF simultaneous dual-filter**, **Arpeggiator** (mode/octaves/gate/rate/sync), and full OLED sound-parameter menu navigation |
| **5** | **Kits** (Drum kits, Sample rows, Multisampling, Per-row params/choke/slice, Kit-affect-entire) | **Partial** | `KitClip`/`KitRow` independent row loops, `SampleVoiceEngine` (CUT/ONCE/LOOP/STRETCH), WAV 16/24/32f loader, Kit hydration | Per-row sample pitch/start/end/reverse/filter/env/pan/volume hydration, **Multisample keyzones (`sampleRanges`)**, **Sample Slicer**, Affect-Entire vs Single-Row edit toggle, Synth/Kit preset browser on OLED |
| **6** | **Modulation** (Mod matrix, LFO1/2 sync, Env1/2, Velocity, Aftertouch, MPE, Gold Knobs, Parameter Automation) | **Partial** | `SubtractivePatchSpec` mod matrix (`Env2`/`LFO1`/`LFO2`/`Vel`/`AT`/`Slide`), `ParameterScope` inheritance, `AutomationLane` edits | Full Official 4.1 patch cable import (`<patchCables>`), LFO sync rates, **Gold-Knob parameter banks & LED bars**, real-time automation recording & playback across synth/kit/song parameters |
| **7** | **Song View** (Tracks/Clips, Sections, Launching, Muting, Cloning, Colour, Solo) | **Partial** | Multi-track `Project`, `Section` launch/auto-repeat, Track Mute, sidebar LEDs (col 16 mute, col 17 section), playhead column | Creating/cloning/deleting clips in Song View, Solo mode, Track colour/reordering, Arming clips for recording, Song-level Master parameters |
| **8** | **Arranger View** (Linear timeline, Recording session→arranger, Editing regions) | **Core + Tests Only** | `Arrangement`, `ArrangementRegion`, `TransportModeController` (`P013` view vs playback mode), XML `<arrangement>` round-trip | Wire Arranger View to 16×8 pad grid + OLED + encoders; import legacy Official 4.1 `<arrangementOnlyTracks>` & `<clipInstances>`; live Session→Arranger recording |
| **9–10** | **Audio & Looping** (Line-in/Mic monitoring, Audio Clips, Overdub, Resampling, Time-stretch) | **Core + Tests Only** | `AudioCaptureSink`, `SampleVoiceEngine` OLA time-stretch, `ClusterSampleCache` LRU | Wire **SSI0 RX DMA** (audio input) in RZ/A1L BSP; input monitoring, Audio Clip creation/recording/overdubbing, live Resampling to `/DELUGE_DDD/SAMPLES/RESAMPLE/`, WAV recording |
| **11** | **Effects** (Delay, Reverb, ModFX Chorus/Flanger/Phaser, Bitcrush/Decimation, EQ, Sidechain, Stutter) | **Partial** | `StereoMasterMixer` with Delay, Reverb, ModFX, 2-band EQ, Saturation/Bitcrush, non-automatable Stutter (`CORE-010`) | **Sidechain / Ducking** (shape, sync, send), Delay analog/digital/ping-pong sync modes, Reverb room-size/damping/width, per-clip & song-master FX parameter menus & XML hydration |
| **12** | **MIDI** (5-pin DIN, USB Host/Device, Channels, CC Learn, MPE, External Clock, MIDI Clips) | **Partial** | 5-pin DIN MIDI in/out + 24-PPQN clock wired on HW; `MidiMpeAdapter` & `MidiInputAdapter` in `src/adapters/io/` | **MIDI Clips** (send sequenced notes/CCs per channel/program/bank), **MIDI CC Learn**, **USB MIDI Device & Host** driver on RZ/A1L, external MIDI clock slave sync, MPE zone config |
| **13** | **CV & Gate** (2× CV, 4× Gate, Calibration, V/Oct, Clock In/Out) | **Core + Tests Only** | `CvGateAdapter` protocol & voltage math in `src/adapters/io/` | Physical **CV DAC SPI** (shared RSPI0 bus arbitration with OLED) & **Gate GPIO / Trigger Clock In+Out** wiring in `src/firmware/rza1_oled/`, **CV Clips**, calibration menu |
| **14** | **System & Persistence** (Official 4.x XML Songs/Presets, Global Settings, Metronome) | **Partial** | `official_xml_importer`/`exporter`, `SdPathPolicy` sandbox, `audit_song_xml.py` gap auditor | Full Official 4.1 XML tag fidelity (audited via `scripts/rethink/audit_song_xml.py` on real songs!), **Metronome**, Global Settings menu (`SETTINGS.XML` inside `/DELUGE_DDD/`), Audio/CPU metrics |

---

## Part 2 — Low-Level Linked BSP Tidy-Up Roadmap

Currently `src/firmware/rza1_oled/CMakeLists.txt` links **69 low-level files (39,803 LOC)** via `rza1_minimal_bsp`:

| Group | Files | LOC | Strategy |
|---|---:|---:|---|
| **Deluge/RZ/A1L peripheral C** (`oled.c`, `oled_low_level.c`, `uart.c`, `sio_char.c`, `ssi.c`, `rspi.c`, `dmac.c`, `timers_interrupts.c`, etc.) | 21 | **3,830** | **Actively tidy & replace with zero-warning C++23 HAL modules** (eliminating legacy bugs & `-Wno-*` warning suppressions) |
| **Cortex-A9/RZ/A1L boot & cache ASM** (`start.S`, `reset_handler.S`, `irqfiq_handler.S`, `l1_cache_*.S`, etc.) | 11 | 1,667 | **Keep stable**, audit symbol contracts & linker layout only |
| **Vendored Renesas SDHI driver** (`src/RZA1/sdhi/*`, `diskio.c`, `sd.c`) | 23 | 12,522 | **Keep vendored & isolated** behind `FatFsSandboxedStorageBackend` |
| **Vendored Elm Chan FatFs** (`ff.c`, `ffsystem.c`, `ffunicode.c`) | 3 | 21,784 | **Keep vendored & isolated** behind `SdPathPolicy` |

### Concrete BSP Tidy-Up Phases (`B1`–`B4`)

- **Phase B1 — OLED + Shared RSPI0 Bus HAL (`rza1_oled_dma.{hpp,cpp}`) — DONE:**
  Replaced legacy `src/deluge/drivers/oled/oled.c` (126 LOC, stale-slot dedup bug) + `src/RZA1/oled/oled_low_level.c` (283 LOC, non-volatile flags, `FREEZE_WITH_ERROR`) with a clean, Quint-aligned, zero-warning C++23 `OledSpiDmaController` supporting both SSD1309 DMA and priority CV-DAC SPI arbitration. Verified in `build-oled/deluge-ddd-oled.bin` (`476,172 B`, 0 legacy OLED linkage).
- **Phase B2 — UART DMA HAL (PIC + DIN MIDI):**
  Replace `src/deluge/drivers/uart/uart.c` + `src/RZA1/uart/sio_char.c` (485 LOC) with a clean, typed, lock-free C++23 SCIF UART DMA ring adapter (eliminating pointer-sign & implicit-declaration warnings).
- **Phase B3 — SSI0 Full-Duplex Audio DMA HAL (TX + RX):**
  Replace `src/deluge/drivers/ssi/ssi.c` + `src/RZA1/ssi/ssi.c` (163 LOC) with a clean C++23 full-duplex SSI0 DMA HAL adding **RX input capture** (required for Official 4.1 Audio Monitoring / Recording / Looping) plus our Quint-verified `leadFrames_` XRUN tracker.
- **Phase B4 — Clean Compiler Warnings on Retained Renesas Silicon Init:**
  Tighten `rza1_minimal_bsp` compile flags by isolating warning suppressions strictly to vendored `sdhi/` + `fatfs/` so all Deluge HAL/firmware code builds cleanly under `-Wall -Wextra` with zero `-Wno-implicit-function-declaration` / `-Wno-incompatible-pointer-types`.

---

## Part 3 — Recommended Parity Execution Order

1. **Immediate (PC-only, no hardware needed):**
   - Finish **Phase B1** (clean C++23 OLED/SPI DMA HAL) + run `audit_song_xml.py` on Official 4.x fixtures.
2. **As soon as SD card reader arrives:**
   - Back up SD card with `scripts/rethink/sd_backup.py`.
   - Run `python scripts/rethink/audit_song_xml.py <backup_dir>` on your **real `/SONGS`, `/SYNTHS`, `/KITS`** to generate an exact ranked list of XML tags & sound features your library uses!
   - Do a quick **Shift-boot smoke test** of `build-oled/deluge-ddd-oled.bin` (Milestone 1 silicon proof: OLED, PIC pads/LEDs, audio out, SD sandbox).
3. **Iterative Official 4.1.4 Parity Sprints (driven by your real-song audit + Guidebook chapters):**
   - **Sprint P1 — Song Fidelity:** Close every Official 4.1 XML & DSP gap reported by `audit_song_xml.py` on your songs (patch cables, multisample keyzones, dual-filter, unison/portamento/ring-mod, sidechain, kit-row params, clip instances/arranger, swing, arpeggiator).
   - **Sprint P2 — On-Device Sequencing & Editing UI:** Wire `SemanticGestureInterpreter`, pad grid scroll/zoom, step/note/velocity/length/probability/undo, Scale/Keyboard view, and Song View clip creation/cloning into `rza1_oled_main.cpp`.
   - **Sprint P3 — Sound/Kit OLED Menus & Gold Knobs:** Full Official 4.1 OLED parameter menu navigation, preset browser (`/SYNTHS`, `/KITS`, `/SAMPLES`), and Gold-Knob parameter pages.
   - **Sprint P4 — Audio Input / Looping / MIDI Clips / CV+Gate / USB MIDI:** Phase B3 SSI0 RX DMA + Audio Clips/Resampling + MIDI/CV clips + USB MIDI.
