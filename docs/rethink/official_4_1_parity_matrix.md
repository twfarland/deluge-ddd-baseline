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
| **1–2** | **Overview & Basic Operation** (Power, SD, 16×8 Pad Grid, Views, Navigation, File Mgmt) | **Wired on HW** | Shift-boot OLED `.bin` (`582.0 KiB`), SD mount & `/DELUGE_DDD/` sandbox, `OledPresetBrowser` (`/SONGS`, `/SYNTHS`, `/KITS`, `/SAMPLES`), 18×8 pad grid RGB streaming across Song/Clip/Keyboard/Arranger views, 6 encoders, Play/Record/Load/Save/Song/Keyboard/SelectEnc/Back/AffectEntire/Shift buttons | Hardware battery ADC readout & full physical button LED matrix validation (`hardware-unverified`) |
| **3** | **Sequencing** (Step entry, Note length/drone, Velocity, Polyrhythm, Probability, Iteration, Cross-screen, Multiply, Euclidean, Swing, Scales, Undo/Redo) | **Wired on HW** | All core sequencing rules (`CORE-001`..`CORE-032`) + **14 Official Scales + custom 12-bit mask**, **Isomorphic Keyboard View**, **Rational Swing**, **Live On-Device Clip Step Editing (`LiveProjectEditor` + `toggleClipStepLive`)**, and **32-level Reversible Undo/Redo** (`Shift+Back` on HW, formally verified in `clip_edit_publish_rt.qnt`) | On-device per-step gesture modifiers (long-press velocity/probability/length encoder tweaks on HW) |
| **4** | **Synthesizers** (Subtractive, 2-op FM, Wavetable, Osc Sync, Ring Mod, Unison, Portamento, Arpeggiator, Patch Menus) | **Wired on HW** | Zero-`libm` Cortex-A9 DSP (`fast_dsp_math.hpp`): `SubtractiveVoiceEngine` (2 osc + noise, Osc2 Sync, Ring Mod, Unison 1–8 + detune + spread, Portamento, Dual-Filter LPF+Drive + HPF, 2 ADSR, 2 LFO, 16-route mod matrix), `OriginalFmVoiceEngine` (2-op FM), `WavetableVoiceEngine`, `RtArpeggiator`, 18-param `OledMenuController`, and `OledPresetBrowser` | Physical 400 MHz RZ/A1L max-polyphony WCET measurement (`hardware-unverified`) |
| **5** | **Kits** (Drum kits, Sample rows, Multisampling, Per-row params/choke/slice, Kit-affect-entire) | **Wired on HW** | `KitClip`/`KitRow`, `SampleVoiceEngine` (CUT/ONCE/LOOP/STRETCH), Multisample keyzones (`sampleRanges`), Reverse, Transpose, **Kit Choke Groups (`chokeGroup` 1..15)**, pure **Sample Slicer** (`sliceSampleEqually`), WAV 16/24/32f loader, `OledPresetBrowser` (`/KITS`, `/SAMPLES`) | On-device Affect-Entire vs Single-Row edit toggle UX polish |
| **6** | **Modulation** (Mod matrix, LFO1/2 sync, Env1/2, Velocity, Aftertouch, MPE, Gold Knobs, Parameter Automation) | **Wired on HW** | 16-route mod matrix + Official 4.1 `<patchCables>` + `<lfo1>`/`<lfo2>` tempo-sync (`syncTicksToLfoHz`), `ParameterScope` inheritance, `AutomationLane` edits, 5 Official `GoldKnobBank`s, and `MidiCcLearnTable` | Live Gold-Knob automation recording pass into clip `AutomationLane`s & physical LED bar feedback |
| **7** | **Song View** (Tracks/Clips, Sections, Launching, Muting, Cloning, Colour, Solo) | **Wired on HW** | Multi-track `Project`, `Section` launch/auto-repeat, Track Mute, **Track Solo (`SetTrackSoloCmd`, Quint-verified zero stuck auditions)**, **Clip Cloning (`cloneTrackClipLive`)**, sidebar LEDs (col 16 mute, col 17 section), playhead column | On-device track colour/reordering UX |
| **8** | **Arranger View** (Linear timeline, Recording session→arranger, Editing regions) | **Wired on HW** | `Arrangement`, `ArrangementRegion`, `TransportModeController` (`P013`), explicit `<arrangement>` AND Official 4.1 **`<clipInstances><clipInstance>`** XML import, `DelugeUiController` Arranger View pad grid | Live Session→Arranger recording pass |
| **9–10** | **Audio & Looping** (Line-in/Mic monitoring, Audio Clips, Overdub, Resampling, Time-stretch) | **Wired on HW** | Full-duplex SSI0 RX DMA stereo capture (`SsiAudioDmaHal`) wired directly into **`processAudioIsrBlockWithInput`** for **Live Input Monitoring (`SetInputMonitorCmd`)** + **Zero-Alloc Stereo Resampling (`StereoResampleRecorder` + `Record` button flushing 16-bit stereo WAV to `/DELUGE_DDD/SAMPLES/RESAMPLE/`)**, `TrackKind::Audio`, OLA time-stretch | Physical RZ/A1L codec ADC gain staging & overdub UX (`hardware-unverified`) |
| **11** | **Effects** (Delay, Reverb, ModFX Chorus/Flanger/Phaser, Bitcrush/Decimation, EQ, Sidechain, Stutter) | **Wired on HW** | 4-wide ARM NEON SIMD `StereoMasterMixer` + zero-`libm` FX rack (`StereoDelayFx` Digital/Analog/PingPong + tempo sync, `StereoReverbFx`, `StereoModFx`, `ToneAndGritFx`, `LiveStutterFx`, `SidechainDuckFx`, `MetronomeClickFx`) controllable live via `SetFxRackCmd`, OLED Menu, and Gold Knobs | Physical 400 MHz silicon listening verification (`hardware-unverified`) |
| **12** | **MIDI** (5-pin DIN, USB Host/Device, Channels, CC Learn, MPE, External Clock, MIDI Clips) | **Wired on HW (DIN + Codec)** | Quint-verified zero-race `ScifUartDmaController`, 5-pin DIN MIDI in/out (NoteOn/Off/CC/Clock/Start/Continue/Stop), sequenced MIDI Clips, **`MidiCcLearnTable`**, **`ExternalMidiClockFollower`** (24-PPQN slave BPM lock), `MidiMpeAdapter`, and **`UsbMidiPacketCodec`** (4-byte USB-MIDI 1.0 packet framing) | Physical RZ/A1L USB0/USB1 PHY silicon bring-up (`hardware-unverified`) |
| **13** | **CV & Gate** (2× CV, 4× Gate, Calibration, V/Oct, Clock In/Out) | **Wired on HW** | `CvGateAdapter`, sequenced CV Clips, physical CV DAC SPI (shared RSPI0 arbitration), 4× physical Gate GPIOs (P2.7/P2.8/P2.9/P4.0, Run & Clock), and **`CvCalibrationProfile`** (per-channel V/Oct scale, cents offset & V-Trig/S-Trig polarity) | Physical Trigger Clock Input ISR & multimeter V/Oct silicon verification (`hardware-unverified`) |
| **14** | **System & Persistence** (Official 4.x XML Songs/Presets, Global Settings, Metronome) | **Wired on HW** | Full Official 4.1.4 XML import + export round-trip (`noteDataWithLift` 22-hex + legacy `noteData` 20-hex, `<clipInstances>`, `<lfo1/2>`, `<delay>`, `<reverb>`, `<sidechain>`, `<unison>`, `<arpeggiator>`, `<patchCables>`, `<sampleRanges>`, `<midiChannel>`, `<cvChannel>`, `<audioTrack>`), **`GlobalSettings` (`/DELUGE_DDD/SETTINGS.XML`)**, `SdPathPolicy` sandbox, Metronome, `audit_song_xml.py` | Real-world SD library XML audit once SD card reader arrives |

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
