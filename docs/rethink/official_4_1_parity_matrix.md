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

| Ch | Official 4.1 Guidebook Area | Current Status | What Exists Today | Remaining Gaps to Reach Full On-Device Official 4.1.4 Parity |
|---:|---|---|---|---|
| **1–2** | **Overview & Basic Operation** (Power, SD, 16×8 Pad Grid, Views, Navigation, File Mgmt) | **Wired on HW (Core Baseline)** | Shift-boot OLED `.bin` (`512.2 KiB`), SD mount & `/DELUGE_DDD/` sandbox, `/SONGS` browser, 18×8 pad grid RGB streaming across Song/Clip/Keyboard/Arranger views, 6 encoders, Play/Load/Save/Song/Keyboard/SelectEnc/Back/AffectEntire/Shift buttons | On-device New Song / New Clip / Delete / Rename workflows, battery & charging status readout, full button LED feedback matrix |
| **3** | **Sequencing** (Step entry, Note length/drone, Velocity, Polyrhythm, Probability, Iteration, Cross-screen, Multiply, Euclidean, Swing, Scales, Undo/Redo) | **Wired on HW (Playback + View)** | All core sequencing rules (`CORE-001`..`CORE-032`) implemented & tested in `src/core/`: step edit, drone sustain, linked/latched probability, 35 N-of-M iterations, cross-screen capture, multiply, Euclidean, undo/redo; **14 Official Scales + custom 12-bit mask**, **Isomorphic Keyboard View**, and **Rational Swing** (`swingAmount`/`swingInterval`) wired into `DelugeApplicationShell` & `DelugeUiController` | Persist on-device Clip View pad step-toggles (`UiToggleStep`), note-length/velocity/probability edits, and Undo/Redo directly back to mutable `Project` clips on HW |
| **4** | **Synthesizers** (Subtractive, 2-op FM, Wavetable, Osc Sync, Ring Mod, Unison, Portamento, Arpeggiator, Patch Menus) | **Wired on HW** | `SubtractiveVoiceEngine` (2 osc + noise, **Osc2 Sync**, **Ring Modulator**, **Unison 1–8 voices + detune + stereo spread**, **Portamento glide**, **Simultaneous Dual-Filter LPF+Drive + independent HPF**, 2 ADSR, 2 LFO, 16-route mod matrix), `OriginalFmVoiceEngine` (2-op FM), `WavetableVoiceEngine`, zero-alloc `RtArpeggiator` (Off/Up/Down/Both/Random, 1–4 octaves), and **18-param OLED Sound/FX/Arp/Swing/Scale/Metronome Menu** (`OledMenuController`) | Extended OLED deep-patch submenus (LFO sync division, full mod-cable editor) & on-device `/SYNTHS` preset browser |
| **5** | **Kits** (Drum kits, Sample rows, Multisampling, Per-row params/choke/slice, Kit-affect-entire) | **Wired on HW (Playback + Slicer)** | `KitClip`/`KitRow` independent row loops, `SampleVoiceEngine` (CUT/ONCE/LOOP/STRETCH), **Multisample keyzones (`sampleRanges` / `sampleStart` / `sampleEnd`)**, **Reverse playback**, **Transpose**, pure **Sample Slicer** (`sliceSampleEqually`), WAV 16/24/32f loader, Kit hydration | Per-row choke groups, Affect-Entire vs Single-Row edit toggle, and on-device `/KITS` & `/SAMPLES` browser |
| **6** | **Modulation** (Mod matrix, LFO1/2 sync, Env1/2, Velocity, Aftertouch, MPE, Gold Knobs, Parameter Automation) | **Wired on HW (Banks + Cables)** | `SubtractivePatchSpec` mod matrix (`Env2`/`LFO1`/`LFO2`/`Vel`/`AT`/`Slide` → LPF/HPF/Pitch/Amp/PW), Official 4.1 `<patchCables>` XML import, `ParameterScope` inheritance, `AutomationLane` edits, **5 Official Gold-Knob Parameter Banks** (`GoldKnobBank`: Filter, Reverb/Delay, ModFX, Arp/Swing, Sidechain/Env) wired to physical Gold Knobs | LFO tempo-sync rates, live Gold-Knob automation recording into clip `AutomationLane`s, and physical Gold-Knob LED bar feedback |
| **7** | **Song View** (Tracks/Clips, Sections, Launching, Muting, Cloning, Colour, Solo) | **Wired on HW** | Multi-track `Project`, `Section` launch/auto-repeat, Track Mute, sidebar LEDs (col 16 mute, col 17 section), playhead column, `DelugeUiController` Song View switching | On-device clip creation/cloning/deletion, Solo mode, track colour/reordering, and arming clips for live recording |
| **8** | **Arranger View** (Linear timeline, Recording session→arranger, Editing regions) | **Wired on HW (View + Playback)** | `Arrangement`, `ArrangementRegion`, `TransportModeController` (`P013` view vs playback mode), XML `<arrangement>` round-trip, `DelugeUiController` Arranger View pad grid | Legacy Official 4.1 `<arrangementOnlyTracks>` / `<clipInstances>` import and live Session→Arranger recording |
| **9–10** | **Audio & Looping** (Line-in/Mic monitoring, Audio Clips, Overdub, Resampling, Time-stretch) | **Wired on HW (Full-Duplex SSI0 RX)** | **Full-duplex SSI0 RX DMA stereo capture** in `SsiAudioDmaHal` (`rza1_ssi_dma.{hpp,cpp}`) & `rza1_board_init.{hpp,cpp}` (`inL_`/`inR_` + `lastInputPeak()`), `TrackKind::Audio` + `<audioTrack>` XML import, `AudioCaptureSink`, `SampleVoiceEngine` OLA time-stretch, `ClusterSampleCache` LRU | Live input-monitoring mix routing, on-device Audio Clip recording/overdubbing, and live Resampling WAV writer into `/DELUGE_DDD/SAMPLES/RESAMPLE/` |
| **11** | **Effects** (Delay, Reverb, ModFX Chorus/Flanger/Phaser, Bitcrush/Decimation, EQ, Sidechain, Stutter) | **Wired on HW** | `StereoMasterMixer` with Delay, Reverb, ModFX, 2-band EQ, Saturation/Bitcrush, non-automatable Stutter (`CORE-010`), plus **Official 4.1 `SidechainDuckFx`** (per-track `sidechainSend`, beat-triggered ducking) and **Metronome (`MetronomeClickFx`)** hydrated from XML and controllable via OLED Menu & Gold Knobs | Delay analog/digital/ping-pong tempo-sync divisions, Reverb room/damping/width menu params, and per-clip FX override menus |
| **12** | **MIDI** (5-pin DIN, USB Host/Device, Channels, CC Learn, MPE, External Clock, MIDI Clips) | **Wired on HW (DIN MIDI + Clips)** | **Zero-race C++23 `ScifUartDmaController`** (Quint-verified), 5-pin DIN MIDI in/out + 24-PPQN clock, `TrackKind::Midi` + `<midiChannel>` XML import, lock-free `SpscRing<ExternalOutputEvent, 64>` driving physical `sendDinMidiChannelMsg()` from sequenced **MIDI Clips**, `MidiMpeAdapter` & `MidiInputAdapter` | **USB MIDI Device & Host** driver on RZ/A1L USB0/USB1 PHY (requires physical silicon testing), MIDI CC Learn, external MIDI clock slave sync |
| **13** | **CV & Gate** (2× CV, 4× Gate, Calibration, V/Oct, Clock In/Out) | **Wired on HW (Physical DAC + 4× Gate)** | `CvGateAdapter` protocol & V/Oct math, `TrackKind::Cv` + `<cvChannel>` XML import, **Physical CV DAC SPI** (`sendPhysicalCvVoltageCode()` via priority RSPI0 bus arbitration) & **4× Physical Gate GPIOs** (P2.7/P2.8/P2.9/P4.0, active-low V-Trig/S-Trig, including Gate 2 Run & Gate 3 Clock pulse) wired to sequenced **CV Clips** | Trigger Clock Input ISR & on-device CV V/Oct calibration menu |
| **14** | **System & Persistence** (Official 4.x XML Songs/Presets, Global Settings, Metronome) | **Wired on HW** | Expanded Official 4.1.4 XML importer (`25+` `<defaultParams>`, `<sampleRanges>`, `<unison>`, `<arpeggiator>`, `<patchCables>`, `<midiChannel>`, `<cvChannel>`, `<audioTrack>`, `swingAmount`/`swingInterval`/`rootNote`/`inKeyMode`/`<modeNotes>`), `SdPathPolicy` `/DELUGE_DDD/` sandbox, `audit_song_xml.py` real-song gap auditor, **Metronome** wired to transport & OLED menu | Global Settings persistence (`SETTINGS.XML` inside `/DELUGE_DDD/`), on-device CPU/RAM telemetry screen |

---

## Part 2 — Low-Level Linked BSP Tidy-Up Status (`Phases B1`–`B4` COMPLETE)

All 8 legacy Deluge/RZ/A1L peripheral C drivers (`oled.c`, `oled_low_level.c`, `uart.c`, `sio_char.c`, `deluge/drivers/ssi/ssi.c`, `RZA1/ssi/ssi.c`, `dmac.c`, `deluge/drivers/rspi/rspi.c`) have been replaced by clean, typed, zero-warning C++23 HAL modules in `src/firmware/rza1_oled/`, compiled under strict `-Wall -Wextra -Werror=return-type` with legacy warning suppressions isolated strictly to vendored Renesas `sdhi/` + Elm Chan `fatfs/`:

| Phase | Replaced Legacy Drivers | New Clean C++23 HAL | Formal / Static Verification |
|---|---|---|---|
| **Phase B1 — OLED + Shared RSPI0 Bus** | `deluge/drivers/oled/oled.c` + `RZA1/oled/oled_low_level.c` (409 LOC) | `rza1_oled_dma.{hpp,cpp}` (`OledSpiDmaController`) | Quint `oled_dma_handshake.qnt` (5,000 traces, 0 violations); fixes stale-slot dedup bug, non-volatile flags & `FREEZE_WITH_ERROR`; adds priority CV-DAC SPI arbitration |
| **Phase B2 — SCIF UART DMA (PIC + DIN MIDI)** | `deluge/drivers/uart/uart.c` + `RZA1/uart/sio_char.c` (485 LOC) | `rza1_uart_dma.{hpp,cpp}` (`ScifUartDmaController`) | Quint `rza1_uart_ssi_hal.qnt` reproduced legacy `uart.c:183` TX-DMA orphan race (`--seed=0x9b85607964b243c7`, 38 ms) and proved critical-section fix (`0` violations across 5,000 traces) |
| **Phase B3 — Full-Duplex SSI0 Audio DMA (TX + RX)** | `deluge/drivers/ssi/ssi.c` + `RZA1/ssi/ssi.c` (163 LOC) | `rza1_ssi_dma.{hpp,cpp}` (`SsiAudioDmaHal`) | Quint `ssi_dma_xrun.qnt` + `rza1_uart_ssi_hal.qnt` (5,000 traces each, 0 violations); adds full-duplex uncached Q31 RX stereo ring for audio input capture |
| **Phase B4 — Typed DMA/RSPI + Strict Warnings** | `deluge/drivers/dmac/dmac.c` + `deluge/drivers/rspi/rspi.c` | `rza1_dma_rspi.hpp` + isolated `rza1_minimal_bsp` flags | `deluge-ddd-oled.elf` builds with `-Wall -Wextra -Werror=return-type`, 0 warnings, `0` legacy `ModelStack`/`Song`/`Sound` symbols, `build-oled/deluge-ddd-oled.bin` (`524,444 B` / `512.2 KiB`) |

Retained unchanged (isolated behind DDD adapter ports):
- **Cortex-A9/RZ/A1L boot & cache ASM** (11 files, 1,667 LOC): startup vectors, MMU TTB, L1 cache ops, IRQ dispatch.
- **Vendored Renesas SDHI driver** (23 files, 12,522 LOC) & **Elm Chan FatFs** (3 files, 21,784 LOC): isolated behind `FatFsSandboxedStorageBackend` + `SdPathPolicy` (`/DELUGE_DDD/` write sandbox).

---

## Part 3 — Next Steps Once Physical SD Card Reader Arrives (`hardware-unverified` Gate)

1. **Back up your physical Deluge SD card** with SHA-256 verification:
   ```sh
   python scripts/rethink/sd_backup.py backup --sd <SD_MOUNT> --out <BACKUP_DIR>
   python scripts/rethink/sd_backup.py verify --sd <SD_MOUNT> --backup <BACKUP_DIR>
   ```
2. **Audit your real `/SONGS`, `/SYNTHS`, `/KITS` XML library on PC:**
   ```sh
   python scripts/rethink/audit_song_xml.py <BACKUP_DIR>/files
   ```
   Any real-world Official 4.x XML tags still used by your songs will be ranked by frequency for immediate follow-up.
3. **Shift-boot smoke test (`docs/rethink/qa/00`–`04`)** with `build-oled/deluge-ddd-oled.bin` on the physical OLED Deluge (verifying OLED SPI DMA, PIC pad/button/encoder UART DMA, SSI0 audio TX+RX, DIN MIDI, CV DAC + 4× Gate outputs, and `/DELUGE_DDD/` SD sandbox on real RZ/A1L silicon).
