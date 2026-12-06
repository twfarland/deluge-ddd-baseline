# Layer 4 Completion Ledger — Bare-Metal RZ/A1L Readiness, SD Preservation Safety & Pre-Hardware QA (`T043`–`T047`)

- **Branch:** `rethink/core-first`
- **Status:** **Layer 4 (`T043`–`T047`) is 100% `integrated`** (**47 / 50** total tasks integrated across Layers 1–4; **Layer 5 (`T048`–`T050`)** is carved out specifically for physical on-Deluge hardware bring-up, manual QA execution, and final legacy `src/deluge/` deletion).
- **Honest hardware boundary:** Bare-metal `arm-none-eabi-g++` 14.2.1 compilation and RZ/A1L ELF linking (`deluge_ddd_baremetal.elf`) are **PASS**; host/QEMU timing and 10,000-block RT soak are **PASS**; physical RZ/A1L hardware execution (I2S DMA, PIC pad matrix, OLED/7-seg display, physical SD FatFs mount, real 400 MHz WCET) remains honestly **`hardware-unverified`** until Layer 5 (`T048`–`T049`).

## 1. Delivered Components

| Task | Scope | Key Files |
| --- | --- | --- |
| **T043** | Reproducible bare-metal `arm-none-eabi` 14.2.rel1 toolchain, Cortex-A9/VFPv3/NEON hard-float CMake toolchain, RZ/A1L SRAM/SDRAM link-check script & ELF verification | `scripts/rethink/Dockerfile.baremetal`, `src/core/toolchain-arm-none-eabi.cmake`, `src/adapters/platform/rza1_baremetal_check.ld`, `src/adapters/platform/rza1_entry.cpp`, `scripts/rethink/check_baremetal.sh` |
| **T044** | SD card state-preservation safety: firmware `SdPathPolicy` (read-only user `/SONGS`, `/SYNTHS`, `/KITS`, `/SAMPLES`; writes/deletes strictly under `/DELUGE_DDD/`; copy-on-write `redirectSavePath`) + host Python CLI `sd_backup.py` (SHA-256 `backup`, `verify`, `stage`, `restore`) + unit tests | `src/adapters/platform/sd_safety.{hpp,cpp}`, `scripts/rethink/sd_backup.py`, `scripts/rethink/test_sd_backup.py` |
| **T045** | Bare-metal `DelugeApplicationShell` composition root wiring Layers 1–3, lock-free `SpscRing<IsrCommand, 64>` main-loop→audio-ISR handoff (0 heap allocations in `processAudioIsrBlock`), explicit deterministic probability ticket generator, and subsystem legacy deletion map | `src/adapters/platform/CMakeLists.txt`, `src/adapters/platform/platform_shell.{hpp,cpp}`, `docs/rethink/legacy-deletion-map.md` |
| **T046** | Automated pre-hardware QA battery: `CoreLayer4Battery` (19th CTest target running a 10,000-block ~29.02s simulated RT soak across Layers 1–4 with live section launches, mutes, stutter, stop/start, and sandboxed XML save/reload), plus unit and zero-alloc ISR tests | `tests/core/layer4_battery.cpp`, `tests/core/layer4_completion_test.cpp`, `tests/core/layer4_allocation_test.cpp`, `tests/core/CMakeLists.txt` |
| **T047** | Manual on-Deluge QA script suite covering both **OLED 4.1** and **Classic 7-segment Numeric 4.0**, including SD backup/verify/rollback, boot/display/grid, sequencing/editing, audio/FX/30-min soak, and MIDI/CV/XML persistence | `docs/rethink/qa/00-sd-backup-and-rollback.md` .. `04-midi-cv-and-persistence-qa.md`, `docs/rethink/core-layer4-complete.md` |

## 2. Executed Verification Gates & Exact Evidence

All commands were executed directly against the repository tree (no skipped or downgraded assertions):

| Gate | Exact Command | Result | Key Observed Metrics |
| --- | --- | --- | --- |
| **Bare-Metal RZ/A1L ELF (`arm-none-eabi-g++` 14.2.1 `-Os`)** | `docker run --rm -v "C:/Users/OEM/dev/DelugeFirmware:/workspace:ro" deluge-rethink-baremetal:local bash -c "sed 's/\r$//' /workspace/scripts/rethink/check_baremetal.sh \| bash -s /workspace"` | **PASS** (`exit 0`) | `ELF32 ARM Version5 EABI hard-float`, `7-A / VFPv3 / NEONv1`; `deluge_ddd_baremetal.elf`: `175,036 B .text` (5.7% of 3 MiB SRAM), `1,792 B .data`, `1,908 B .bss`, `32,772 B .stack` in SRAM + `16 MiB .heap` in 64 MiB SDRAM |
| **Host 64-bit Debug (GCC 14.2)** | `docker run --rm -v "C:/Users/OEM/dev/DelugeFirmware:/workspace:ro" deluge-rethink:local bash -c "sed 's/\r$//' /workspace/scripts/rethink/check_host.sh \| bash -s /workspace"` | **PASS** (`exit 0`) | **19/19** CTest targets pass (`CoreTests`, `CoreAllocationTests` including `Layer4ZeroAllocIsr` = 0 heap allocations, `CoreLayer4Battery` 10,000-block soak in `1.94 s`) |
| **Host 32-bit Debug (`-m32`, GCC 14.2)** | Same `check_host.sh` step 2 | **PASS** (`exit 0`) | **19/19** CTest targets pass (`CoreLayer4Battery` in `3.81 s`) |
| **Host 64-bit ASan + UBSan + LSan** | Same `check_host.sh` step 3 | **PASS** (`exit 0`) | **18/18** CTest targets pass (`-E CoreAllocationTests`; `CoreLayer4Battery` in `6.83 s`, 0 leaks, 0 UB) |
| **ARMv7-A Cortex-A9/NEON + `qemu-arm`** | `docker run --rm -v "C:/Users/OEM/dev/DelugeFirmware:/workspace:ro" deluge-rethink-arm:local bash -c "sed 's/\r$//' /workspace/scripts/rethink/check_arm.sh \| bash -s /workspace"` | **PASS** (`exit 0`) | **19/19** CTest targets pass under `qemu-arm` 8.2.2 (`CoreLayer4Battery` 10,000-block ~29.02s soak completed in `13.64 s` emulated, `hardware-unverified`) |
| **Python Plan & Harness + SD Backup CLI** | `python -m unittest discover -s scripts/rethink -p "test_*.py" -v` | **PASS** (`exit 0`) | **111/111** tests pass (including `test_sd_backup.py` backup/verify/stage/restore/tamper-detection tests) |
| **Plan Consistency** | `python scripts/rethink/check_plan.py` | **PASS** (`exit 0`) | `Plan consistent: 50 tasks, 50 scenario specifications.` |
| **Forbidden-Dependency Boundary Scan** | `Select-String -Path src/core/*,src/audio/*,src/adapters/persistence/*,src/adapters/io/*,src/adapters/ui/*,src/adapters/media/*,src/adapters/platform/* -Pattern "deluge/\|ModelStack\|currentSong\|FatFs\|RZA1"` | **PASS** (`exit 0`) | `0` matches across all 7 new targets |
| **Legacy DBT v22 Firmware Configure** | Inside `check_arm.sh` step 4 | **`blocked`** (expected) | `toolchain/v22/linux-x86_64/arm-none-eabi-gcc/bin/arm-none-eabi-g++` not bundled in checkout; new stack compiles bare-metal via `deluge-rethink-baremetal:local` (Arm GNU 14.2.rel1) |

## 3. Bare-Metal Per-Library Object Footprint (`arm-none-eabi-g++` 14.2.1, `-Os`, Cortex-A9/VFPv3/NEON)

| Library | `.text` (bytes) | `.data` (bytes) | `.bss` (bytes) |
| --- | ---: | ---: | ---: |
| `src/core` (`deluge_core`) | 140,730 | 0 | 0 |
| `src/audio` (`deluge_audio`) | 32,357 | 0 | 0 |
| `src/adapters/persistence` (`deluge_persistence`) | 42,571 | 0 | 0 |
| `src/adapters/io` (`deluge_io_adapters`) | 11,053 | 0 | 0 |
| `src/adapters/ui` (`deluge_ui_adapter`) | 16,079 | 0 | 0 |
| `src/adapters/media` (`deluge_media_adapter`) | 4,400 | 0 | 0 |
| `src/adapters/platform` (`deluge_platform`) | 17,492 | 0 | 0 |
| **Linked `deluge_ddd_baremetal.elf` (with newlib/libstdc++ GC'd)** | **175,036** | **1,792** | **1,908** (+ 32 KiB `.stack` SRAM, 16 MiB `.heap` SDRAM) |

**Zero bytes of static mutable `.data` or `.bss`** exist in any of the seven new C++23 libraries.

## 4. PC Pre-Hardware Hardening Addendum (Multi-Track Hydration, WAV Codec, Zero-OS Bare-Metal QEMU & Modularity Refactor)

Following Layer 4 completion, an additional PC pre-hardware tightening pass strengthened everything verifiable without physical RZ/A1L silicon:

- **RIFF WAV Codec (`src/adapters/media/wav_codec.{hpp,cpp}`):** Pure byte-span 16-bit PCM, 24-bit PCM, and 32-bit IEEE float mono/stereo decoder + canonical 16-bit stereo encoder.
- **Full Multi-Track Official 4.x XML → Layer 3 DSP Hydration (`src/adapters/platform/platform_shell.{hpp,cpp}`):** `DelugeApplicationShell` dynamically hydrates up to 16 simultaneous tracks (Subtractive, 2-op FM, Wavetable, WAV-backed Multisample/Kit with fallback drum synth) via `createFromSongFile(...)` while maintaining **0 heap allocations** in `processAudioIsrBlock` across all 4 engine types simultaneously.
- **PC Song Audition & Batch-Audit CLI (`CoreSongAudition`, 20th CTest target) + Interactive Browser 128x48 OLED & Pad Simulator (`scripts/rethink/deluge_sim.py`):** Loads real backed-up `/SONGS/*.XML` + `/SAMPLES/*.WAV` strictly read-only, renders playable `.wav` previews, batch-audits entire SD song libraries, and confines saves to `/DELUGE_DDD/`.
- **Zero-OS Bare-Metal Cortex-A9 Execution (`scripts/rethink/check_qemu_baremetal.sh`):** Boots a raw `arm-none-eabi` Cortex-A9 ELF (`qemu_vexpress_a9_boot.S` enabling CP10/CP11 VFPv3/NEON + C++ `__libc_init_array`) under `qemu-system-arm -M vexpress-a9` (no Linux kernel / no glibc), executing 4-track synthesis (8,192 stereo frames), SPSC stutter, `SdPathPolicy`, and WAV round-trip (`BAREMETAL_QEMU_CORTEX_A9_PASSED`, exit `0`).
- **Modularity & Hygiene Guard (`scripts/rethink/check_code_hygiene.py`):** Decomposed all long functions across `src/core/`, `src/audio/`, and `src/adapters/` (including extracting `mini_xml_parser.{hpp,cpp}`) so every function across all 74 C++ files is **`<= 90` lines** (longest = `88` lines, strictly enforced by default `--max-func-lines 90`), with `0` forbidden legacy dependencies.
- **Zero-Allocation 128×48 SSD1309 OLED + 18×8 RGB Pad Grid + Quadrature Encoders + 5-Pin DIN MIDI Stream (`src/adapters/ui/{oled_framebuffer,pad_grid_renderer}.{hpp,cpp}`, `src/adapters/io/din_midi_stream.{hpp,cpp}`):** Pure, zero-allocation hardware display/input/MIDI adapters covered by deterministic unit tests and zero-allocation proofs (`layer4_completion_test.cpp`, `layer4_allocation_test.cpp`).
- **Official 4.x XML Fidelity & Zero-Alloc Live SPSC Controls (`official_xml_importer.cpp`, `platform_shell.{hpp,cpp}`, `subtractive_engine.{hpp,cpp}`):** Parses Official 4.x `0xXXXXXXXX` signed hex `<defaultParams>` (`env1*`, `lpfFrequency`, `lpfResonance`, `volume`, `pan`, `reverbAmount`, `delayFeedback`) and exact fractional `timePerTimerTick` + `timerTickFraction` + `insideWorldTickMagnitude` BPM, plus zero-alloc lock-free SPSC ISR commands for live `SetTempoBpm` (monotonically re-anchored), `SetTrackFilter`, `AdjustTrackFx`, and `AuditionNoteOn`/`AuditionNoteOff`.
- **Shift-Bootable RZ/A1L OLED Firmware Target (`src/firmware/rza1_oled/` + `scripts/rethink/build_deluge_oled_bin.sh`):** Standalone bare-metal Cortex-A9 target linking Layers 1–4 with minimal Renesas RZ/A1L BSP + FatFs (hard-gated through `SdPathPolicy` in `FatFsSandboxedStorageBackend`), wiring RSPI0 OLED DMA, 18×8 PIC RGB pad grid + interactive pad audition/mute/section launch, all 6 Port 1 hardware quadrature encoders (Select, Tempo, Scroll X/Y, Gold Knobs 0/1), and 5-pin DIN MIDI In/Out (31250 baud Note + 24-PPQN Clock/Start/Stop). Emits `build-oled/deluge-ddd-oled.bin` (`474,764` bytes / `463.6 KiB`, `code_start = code_execute = 0x20032B00`, `code_end = 0x200B0000`, `.BootLoad_ValidProgramTest.` verified at exact byte offset `0x2C`, and `0` legacy `ModelStack`/`currentSong`/`AudioEngine::`/`StorageManager::` symbols). Physical Shift-boot execution remains **`hardware-unverified`**.
- **One-Command Verification Runner (`scripts/rethink/verify_all.ps1`):** Sequentially executes all 8 PC gates (plan, code hygiene `<= 90` lines/fn, 113 Python tests, 64/32/ASan host CTest 20/20/19, ARMv7-A/`qemu-arm` 20/20, bare-metal RZ/A1L ELF + `0 B` `.data`/`.bss` audit, zero-OS bare-metal Cortex-A9 QEMU execution, and Shift-bootable OLED `.bin` build + audit) — **8/8 PASS**.

## 5. Layer 5 Handoff — Physical On-Deluge Bring-Up (`T048`–`T050`)

Layer 4 completes everything verifiable without physical RZ/A1L hardware. Layer 5 (`pending`) covers:
1. **`T048`:** Wire concrete RZ/A1L peripheral drivers (I2S SSI DMA audio, PIC UART pad/encoder, OLED SPI / 7-segment display, MIDI UART/USB, DAC CV/Gate, FatFs SD-sandboxed backend) into `DelugeApplicationShell` and emit a Shift-bootable `.bin` image with `/DELUGE_DDD/` write isolation enabled by default.
2. **`T049`:** Execute Manual QA Scripts [`00-sd-backup-and-rollback.md`](qa/00-sd-backup-and-rollback.md) through [`04-midi-cv-and-persistence-qa.md`](qa/04-midi-cv-and-persistence-qa.md) on physical Deluge hardware (OLED 4.1 and/or Classic 7-segment 4.0) and record real 400 MHz RZ/A1L audio-ISR WCET (< 2.90 ms) and 30-minute soak results.
3. **`T050`:** Delete superseded `src/deluge/` paths per [legacy-deletion-map.md](legacy-deletion-map.md) once physical QA sign-off is complete.
