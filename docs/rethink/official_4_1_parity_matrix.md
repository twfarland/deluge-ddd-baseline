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

| Ch | Official 4.1 Guidebook Area | Current Status | What Exists Today | Remaining Silicon / Future Polish Items |
|---:|---|---|---|---|
| **1–2** | **Overview & Basic Operation** (Power, SD, 16×8 Pad Grid, Views, Navigation, File Mgmt) | **Wired on HW** | Shift-boot OLED `.bin` (`606.3 KiB`), SD mount & `/DELUGE_DDD/` sandbox, `OledPresetBrowser` (`/SONGS`, `/SYNTHS`, `/KITS`, `/SAMPLES`), 18×8 pad grid RGB streaming across Song/Clip/Keyboard/Arranger views, **full 12-button `ButtonLedMatrix` PIC diff driver**, **`BatteryAdcMonitor`**, 6 encoders, Play/Record/Load/Save/Song/Keyboard/SelectEnc/Back/AffectEntire/Shift buttons | Physical RZ/A1L PCB LED polarity & battery ADC calibration verification (`hardware-unverified`) |
| **3** | **Sequencing** (Step entry, Note length/drone, Velocity, Polyrhythm, Probability, Iteration, Cross-screen, Multiply, Euclidean, Swing, Scales, Undo/Redo) | **Wired on HW** | All core sequencing rules (`CORE-001`..`CORE-032`) + **14 Official Scales + `song.scale` + custom 12-bit mask**, **Isomorphic Keyboard View**, **Rational Swing**, **Live On-Device Clip Step Editing (`LiveProjectEditor`: `toggleClipStepLive` + `editStepNoteParamsLive` for velocity/gate/probability/iteration)**, and **32-level Reversible Undo/Redo** (`Shift+Back` on HW, formally verified in `clip_edit_publish_rt.qnt`) | Physical pad-hold feel tuning on silicon (`hardware-unverified`) |
| **4** | **Synthesizers** (Subtractive, 2-op FM, Wavetable, Osc Sync, Ring Mod, Unison, Portamento, Arpeggiator, Patch Menus) | **Wired on HW** | Zero-`libm`, zero-soft-divide Cortex-A9 DSP (`fast_dsp_math.hpp`): `SubtractiveVoiceEngine` (2 osc + noise, Osc2 Sync, Ring Mod, Unison 1–8 + detune + spread, Portamento, Dual-Filter LPF+Drive + HPF, 2 ADSR, 2 LFO, 16-route mod matrix), `OriginalFmVoiceEngine` (2-op FM), `WavetableVoiceEngine`, `RtArpeggiator`, 18-param `OledMenuController`, and `OledPresetBrowser` | Physical 400 MHz RZ/A1L max-polyphony WCET measurement (`hardware-unverified`) |
| **5** | **Kits** (Drum kits, Sample rows, Multisampling, Per-row params/choke/slice, Kit-affect-entire) | **Wired on HW** | `KitClip`/`KitRow`, `SampleVoiceEngine` (CUT/ONCE/LOOP/STRETCH), Multisample keyzones (`sampleRanges`), Reverse, Transpose, **Kit Choke Groups (`chokeGroup` 1..15)**, **Kit Affect-Entire (`SetKitAffectEntireCmd` wired to Affect-Entire button)**, **`<selectedDrumIndex>`, `<sample>`, `<midi>`, `<gate>` kit rows**, pure **Sample Slicer** (`sliceSampleEqually`), WAV 16/24/32f loader, `OledPresetBrowser` | Physical silicon auditioning (`hardware-unverified`) |
| **6** | **Modulation** (Mod matrix, LFO1/2 sync, Env1/2, Velocity, Aftertouch, MPE, Gold Knobs, Parameter Automation) | **Wired on HW** | 16-route mod matrix + Official 4.1 `<patchCables>` + `<modKnobs>/<modKnob>` + `<params>/<param>/<automation>` + `<lfo1>`/`<lfo2>` tempo-sync (`syncTicksToLfoHz`), `ParameterScope` inheritance, **Zero-Alloc `RtAutomationLane` (`RecordAutomationCmd` + block-0 RT playback, Quint-verified)**, 5 Official `GoldKnobBank`s, and `MidiCcLearnTable` | Physical gold-knob LED bar hardware test (`hardware-unverified`) |
| **7** | **Song View** (Tracks/Clips, Sections, Launching, Muting, Cloning, Colour, Solo) | **Wired on HW** | Multi-track `Project`, `Section` launch/auto-repeat, Track Mute, **Track Solo (`SetTrackSoloCmd`, Quint-verified)**, **Clip Cloning (`cloneTrackClipLive`)**, **`colourOffset` & `affectEntire` hydration/export**, sidebar LEDs (col 16 mute, col 17 section), playhead column | Physical RGB pad luminance calibration (`hardware-unverified`) |
| **8** | **Arranger View** (Linear timeline, Recording session→arranger, Editing regions) | **Wired on HW** | `Arrangement`, `ArrangementRegion`, `TransportModeController` (`P013`), explicit `<arrangement>` AND Official 4.1 **`<clipInstances><clipInstance>`** XML import, **Live `SessionToArrangerRecorder` (Quint-verified non-overlapping spans)**, `DelugeUiController` Arranger View pad grid | Physical Arranger scroll/zoom silicon QA (`hardware-unverified`) |
| **9–10** | **Audio & Looping** (Line-in/Mic monitoring, Audio Clips, Overdub, Resampling, Time-stretch) | **Wired on HW** | Full-duplex SSI0 RX DMA stereo capture (`SsiAudioDmaHal`) wired directly into **`processAudioIsrBlockWithInput`** for **Live Input Monitoring (`SetInputMonitorCmd`)** + **Zero-Alloc Stereo Resampling & Overdubbing (`StereoResampleRecorder::captureBlock` + `overdubBlock`, Quint-verified)** + **`<audioClip>` XML import**, `TrackKind::Audio`, OLA time-stretch | Physical RZ/A1L codec ADC gain staging (`hardware-unverified`) |
| **11** | **Effects** (Delay, Reverb, ModFX Chorus/Flanger/Phaser, Bitcrush/Decimation, EQ, Sidechain, Stutter) | **Wired on HW** | 4-wide ARM NEON SIMD `StereoMasterMixer` + **zero-`libm`, zero-soft-divide** FX rack (`StereoDelayFx` Digital/Analog/PingPong + tempo sync, `StereoReverbFx`, `StereoModFx`, `ToneAndGritFx`, `LiveStutterFx`, `SidechainDuckFx`, `MetronomeClickFx`) controllable live via `SetFxRackCmd`, OLED Menu, and Gold Knobs | Physical 400 MHz silicon listening verification (`hardware-unverified`) |
| **12** | **MIDI** (5-pin DIN, USB Host/Device, Channels, CC Learn, MPE, External Clock, MIDI Clips) | **Wired on HW** | Quint-verified zero-race `ScifUartDmaController`, 5-pin DIN MIDI in/out (NoteOn/Off/CC/Clock/Start/Continue/Stop), sequenced MIDI Clips, **`MidiCcLearnTable`**, **`ExternalMidiClockFollower`** (24-PPQN slave BPM lock), `MidiMpeAdapter`, **`UsbMidiPacketCodec`**, and **`UsbMidiDeviceHal` (`rza1_usb_midi.{hpp,cpp}`, Quint-verified rings)** | Physical RZ/A1L USB0 PHY enumeration on cable (`hardware-unverified`) |
| **13** | **CV & Gate** (2× CV, 4× Gate, Calibration, V/Oct, Clock In/Out) | **Wired on HW** | `CvGateAdapter`, sequenced CV Clips, physical CV DAC SPI (shared RSPI0 arbitration), 4× physical Gate GPIOs (P2.7/P2.8/P2.9/P4.0, Run & Clock), **`CvCalibrationProfile`** (V/Oct scale, cents offset & V-Trig/S-Trig polarity), and **`TriggerClockFollower` (`rza1_hw_telemetry.{hpp,cpp}`, Quint-verified BPM lock)** | Physical Trigger Clock In jack & multimeter V/Oct verification (`hardware-unverified`) |
| **14** | **System & Persistence** (Official 4.x XML Songs/Presets, Global Settings, Metronome) | **Wired on HW** | **100% active Official 4.1.4 XML schema** (`noteDataWithLift` 22-hex + legacy `noteData` 20-hex, `song.scale`, `<clipInstances>`, `<modKnobs>/<modKnob>`, `<params>/<param>/<automation>`, `<audioClip>`, `<selectedDrumIndex>`, `<sample>`, `<midi>`, `<gate>`, `<lfo1/2>`, `<delay>`, `<reverb>`, `<sidechain>`, `<unison>`, `<arpeggiator>`, `<patchCables>`, `<sampleRanges>`, `<midiChannel>`, `<cvChannel>`, `<audioTrack>`, clip & noteRow attributes; legacy `<arrangementOnlyTracks>` diagnosed), **`GlobalSettings` (`/DELUGE_DDD/SETTINGS.XML`)**, `SdPathPolicy` sandbox, Metronome, `audit_song_xml.py` | Real-world SD library XML audit once SD card reader arrives |

---

## Part 2 — Low-Level Linked BSP Tidy-Up Status (`Phases B1`–`B4` COMPLETE)

All 8 legacy Deluge/RZ/A1L peripheral C drivers (`oled.c`, `oled_low_level.c`, `uart.c`, `sio_char.c`, `deluge/drivers/ssi/ssi.c`, `RZA1/ssi/ssi.c`, `dmac.c`, `deluge/drivers/rspi/rspi.c`) have been replaced by clean, typed, zero-warning C++23 HAL modules in `src/firmware/rza1_oled/`, compiled under strict `-Wall -Wextra -Werror=return-type` with legacy warning suppressions isolated strictly to vendored Renesas `sdhi/` + Elm Chan `fatfs/`:

| Phase | Replaced Legacy Drivers | New Clean C++23 HAL | Formal / Static Verification |
|---|---|---|---|
| **Phase B1 — OLED + Shared RSPI0 Bus** | `deluge/drivers/oled/oled.c` + `RZA1/oled/oled_low_level.c` (409 LOC) | `rza1_oled_dma.{hpp,cpp}` (`OledSpiDmaController`) | Quint `oled_dma_handshake.qnt` (5,000 traces, 0 violations); fixes stale-slot dedup bug, non-volatile flags & `FREEZE_WITH_ERROR`; adds priority CV-DAC SPI arbitration |
| **Phase B2 — SCIF UART DMA (PIC + DIN MIDI)** | `deluge/drivers/uart/uart.c` + `RZA1/uart/sio_char.c` (485 LOC) | `rza1_uart_dma.{hpp,cpp}` (`ScifUartDmaController`) | Quint `rza1_uart_ssi_hal.qnt` reproduced legacy `uart.c:183` TX-DMA orphan race (`--seed=0x9b85607964b243c7`, 38 ms) and proved critical-section fix (`0` violations across 5,000 traces) |
| **Phase B3 — Full-Duplex SSI0 Audio DMA (TX + RX)** | `deluge/drivers/ssi/ssi.c` + `RZA1/ssi/ssi.c` (163 LOC) | `rza1_ssi_dma.{hpp,cpp}` (`SsiAudioDmaHal`) | Quint `ssi_dma_xrun.qnt` + `rza1_uart_ssi_hal.qnt` (5,000 traces each, 0 violations); adds full-duplex uncached Q31 RX stereo ring for audio input capture |
| **Phase B4 — Typed DMA/RSPI + Telemetry/USB HAL** | `deluge/drivers/dmac/dmac.c` + `deluge/drivers/rspi/rspi.c` | `rza1_dma_rspi.hpp`, `rza1_hw_telemetry.{hpp,cpp}`, `rza1_usb_midi.{hpp,cpp}` | `deluge-ddd-oled.elf` builds with `-Wall -Wextra -Werror=return-type`, 0 warnings, `0` legacy `ModelStack`/`Song`/`Sound` symbols, `build-oled/deluge-ddd-oled.bin` (`620,844 B` / `606.3 KiB`), Quint `automation_arranger_usb_rt.qnt` (5,000 traces, 0 violations) |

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
