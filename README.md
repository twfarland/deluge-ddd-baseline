# Deluge DDD Baseline (`rethink/core-first`)

An independent, core-first, Domain-Driven Design (DDD) redesign of the [Synthstrom Audible Deluge](https://synthstrom.com/product/deluge/) firmware.

> **Status:** **Official 4.1.4 OLED Parity Baseline + Low-Level RZ/A1L BSP Tidy-Up (`Phases B1–B4`) + ARM NEON Zero-`libm`/Zero-Soft-Divide DSP Optimization + Vestigial Legacy Tree Deletion + Native GitHub Actions DDD CI complete & verified across 8/8 PC gates + 7 Quint formal concurrency models (35,000 traces, 0 violations)** — standalone Shift-bootable RZ/A1L OLED `.bin` built & audited on PC ([build-oled/deluge-ddd-oled.bin](build-oled/deluge-ddd-oled.bin), `608.0 KiB`, `0` legacy `ModelStack`/`Song`/`Sound` symbols, `0 B` `.data`/`.bss` across all 7 DDD libraries; `src/deluge/` (`238,028` LOC) and upstream website/contrib/toolchain/CI clutter deleted and archived losslessly on git tag `archive/legacy-reference`, reducing the repository from `3,418` to `475` tracked files; `21,805 LOC` across `130` DDD/HAL files = `90.8%` reduction; `<=69L/fn`, `<=584L/file`, `<=7p`, `0` hygiene warnings, `0` gotos, `0` raw `new`/`malloc`/`free`; Release `-O3` 10k-block RT soak `avg=32.7 µs`, `p99=77.2 µs` = `88.8×` faster than real-time). **Physical Deluge hardware execution remains `hardware-unverified`** (Layer 5 `T048`–`T050` is pending for on-Deluge Shift-boot QA). Always run `sd_backup.py backup` + `verify` before staging onto a physical Deluge SD card. For daily-driver firmware today, use [Deluge Community Firmware](https://delugecommunity.com/) or official Synthstrom Audible releases.

## Goals of This Fork

1. **Original official 4.x musical behavior first:** Establish a clean, deterministic baseline covering official 4.x sequencing, editing, performance, persistence, and synthesis semantics before adding extensions.
2. **Parallel replacement core (not legacy file shuffling):** Build a host- and ARMv7-A-testable C++23 core alongside the legacy `src/deluge/` tree, bridge proven legacy DSP/drivers through narrow adapters, and delete superseded legacy paths once replacement ownership is complete.
3. **Strict architectural boundaries:** Separate **Composition** (authored musical intent), **Performance** (running transport/scheduling/conditions), and **Device Realization** (DSP, media, persistence, UI, RZ/A1L hardware). `ModelStack`, `currentSong`, GUI views, FatFs, and hardware registers are forbidden inside `src/core/` and `src/audio/`.
4. **Explicit state, strong types, and real-time honesty:** Checked value types, atomic reversible edit transactions, explicit time/RNG inputs, zero-allocation steady-state RT stepping, and honest verification labels (`pass` / `fail` / `blocked` / `hardware-unverified`).

### Explicit Non-Goals

- Carrying forward every community feature (DX7, session grid, automation/velocity editors, horizontal menus, etc.) into the initial baseline.
- Upstream PR acceptance into `SynthstromAudible/DelugeFirmware`.
- Keeping every intermediate commit bootable on physical hardware while the replacement core is built.

## Architecture Layout

```text
src/core/                 Portable C++23 domain core (composition, editing, performance,
                          RT step, multi-track Project/Kit/Section, Arranger, musical tools,
                          parameter inheritance, live recording, native codecs) — 0 legacy includes
src/audio/                Explicit patch / voice / render interfaces — 0 legacy includes
src/adapters/
  persistence/            Anti-corruption official 4.x XML importer/exporter
  dsp/                    Q31 fixed-point DSP adapter boundary
  io/                     MIDI / MPE / CV / Gate / Clock adapters
  ui/                     Semantic gesture interpreter, OLED/7-segment view models & zero-alloc 128x48 SSD1309 framebuffer
  media/                  LRU cluster sample cache, RIFF WAV codec (16/24-bit PCM & 32-bit float) & audio regions
  platform/               Bare-metal multi-track DelugeApplicationShell (up to 16 hydrated engines),
                          zero-alloc SPSC ISR queue, /DELUGE_DDD/ SD sandbox & bare-metal Cortex-A9 QEMU harness
src/firmware/rza1_oled/   Standalone Shift-bootable RZ/A1L OLED firmware target linking Layers 1-4 + minimal BSP/FatFs
                          (0 legacy ModelStack/Song/Sound symbols; emits build-oled/deluge-ddd-oled.bin)
tests/core/               Deterministic host, allocation-failure, zero-alloc RT, 10,000-block soak battery
                          (`CoreLayer4Battery`), real-SD song audition CLI (`CoreSongAudition`) & ARMv7-A/QEMU tests
docs/rethink/             Scope, ADRs, behavioral contracts, roadmaps, ledgers, legacy deletion
                          map, manual on-Deluge QA scripts (`qa/00`..`04`), and task queue
scripts/rethink/          Plan checker, code hygiene guard (`check_code_hygiene.py`, <=90 lines/fn), SHA-256 SD
                          backup/stage/restore CLI (`sd_backup.py`), interactive PC OLED/pad simulator (`deluge_sim.py`),
                          one-command verifier (`verify_all.ps1`), and RZ/A1L OLED .bin builder (`build_deluge_oled_bin.sh`)
src/RZA1/                 Minimal vendored Renesas RZ/A1L boot ASM, GIC/cache/SDHI BSP & 8-file deluge_bsp compat headers
src/fatfs/                Vendored Elm Chan FatFs (sandboxed behind FatFsSandboxedStorageBackend)
(Legacy src/deluge/ deleted; archived losslessly at git tag `archive/legacy-reference`)
```

## Current Progress

**47 / 50** tasks across **Layers 1–4** (`T001`–`T047`) are `integrated`. **Layer 5 (`T048`–`T050`)** is carved out specifically for physical on-Deluge hardware bring-up, manual QA execution, and final legacy `src/deluge/` deletion:

| Layer | Progress | Summary |
|---|---:|---|
| **Layer 1 — DDD Core & Sequencing (`src/core`)** | **100%** | Complete zero-legacy C++23 domain core (`140.7 KiB` bare-metal `-Os`, `0 B` `.data`/`.bss`). Passes 64-bit, 32-bit, ASan/UBSan/LSan, zero-alloc RT checks, ARMv7-A/`qemu-arm`, and bare-metal `arm-none-eabi`. See [core-layer1-complete.md](docs/rethink/core-layer1-complete.md). |
| **Layer 2 — Persistence, I/O & Semantic UI (`src/adapters/{persistence,io,ui}`)** | **100%** | Complete official 4.x XML song/preset importer & exporter (`CORE-002` preset exclusion, `<arrangement>` round-trip, numeric entities), bidirectional MIDI/MPE/CV/24-PPQN clock adapters + `LiveRecorder` bridge, and full OLED + classic 7-segment numeric Session/Arranger/Clip/Kit UI flows (`0 B` `.data`/`.bss`). See [core-layer2-complete.md](docs/rethink/core-layer2-complete.md). |
| **Layer 3 — Audio DSP, Effects & Sample Media (`src/audio`, `src/adapters/media`)** | **100%** | Complete zero-allocation stereo Subtractive (dual osc/ADSR/LFO + 16-route ModMatrix + TPT SVF), original 4.x 2-op FM (no DX7), multi-frame Wavetable, Stereo FX rack (PingPong/Analog/Digital Delay, Chorus/Flanger/Phaser, Reverb, 2-band EQ/Sat/Bitcrush/Decimate, non-automatable Stutter), StereoMasterMixer, LRU `ClusterSampleCache`, Multisample/Kit (`Cut`/`Once`/`Loop`/OLA `Stretch`), and `AudioClipLooper` (`0 B` `.data`/`.bss`). See [core-layer3-complete.md](docs/rethink/core-layer3-complete.md). |
| **Layer 4 — Bare-Metal Readiness, SD Safety & Pre-Hardware QA (`src/adapters/platform`)** | **100%** | Bare-metal `arm-none-eabi-g++` 14.2.1 Cortex-A9/VFPv3/NEON RZ/A1L ELF link verification (`175.0 KiB .text` out of 3 MiB SRAM, `0 B` `.data`/`.bss` across all 7 libraries), `/DELUGE_DDD/` firmware SD write-sandbox (`SdPathPolicy`) + host SHA-256 `sd_backup.py` CLI, `DelugeApplicationShell` with zero-alloc SPSC audio-ISR handoff, `CoreLayer4Battery` 10,000-block soak (`19/19` CTest across 64/32/ARMv7-A/`qemu-arm`, `18/18` ASan/UBSan/LSan), [legacy-deletion-map.md](docs/rethink/legacy-deletion-map.md), and manual on-Deluge QA suite (`docs/rethink/qa/00`–`04`). See [core-layer4-complete.md](docs/rethink/core-layer4-complete.md). |
| **Layer 5 — Physical On-Deluge Bring-Up, Manual QA & Legacy Deletion (`T048`–`T050`)** | **0% (`pending`)** | Wire concrete RZ/A1L peripheral drivers (I2S DMA, PIC, OLED/7-seg, UART/USB MIDI, DAC CV, FatFs SD-sandbox) into a Shift-bootable `.bin`, run manual QA scripts `00`–`04` on physical Deluge hardware (`hardware-unverified` until complete), measure 400 MHz WCET, and delete superseded `src/deluge/` paths. |

## Verification

```sh
# One-command full PC verification suite (Windows PowerShell — runs all 8 gates + builds OLED .bin)
powershell -ExecutionPolicy Bypass -File scripts/rethink/verify_all.ps1

# Or run individual gates:
# Plan consistency, code-hygiene modularity guard (<=90 lines/fn) & Python tests (113 tests)
python scripts/rethink/check_plan.py
python scripts/rethink/check_code_hygiene.py
python -m unittest discover -s scripts/rethink -p "test_*.py"

# Preserve your existing Deluge SD card & audition your songs on PC before touching hardware
python scripts/rethink/sd_backup.py backup --sd <SD_MOUNT> --out <BACKUP_DIR>
python scripts/rethink/sd_backup.py verify --sd <SD_MOUNT> --backup <BACKUP_DIR>
python scripts/rethink/deluge_sim.py --sd <BACKUP_DIR>/files --port 8765

# 64-bit Debug, 32-bit Debug, and 64-bit ASan/UBSan/LSan (Docker GCC 14 — 20/20, 20/20, 19/19)
docker build -t deluge-rethink:local -f scripts/rethink/Dockerfile scripts/rethink
docker run --rm -v "$PWD:/workspace:ro" deluge-rethink:local bash /workspace/scripts/rethink/check_host.sh /workspace

# ARMv7-A Cortex-A9/NEON cross-compile, footprint, and qemu-arm tests (20/20)
docker build -t deluge-rethink-arm:local -f scripts/rethink/Dockerfile.arm scripts/rethink
docker run --rm -v "$PWD:/workspace:ro" deluge-rethink-arm:local bash /workspace/scripts/rethink/check_arm.sh /workspace

# Bare-metal arm-none-eabi 14.2.rel1 RZ/A1L ELF + zero-OS Cortex-A9 QEMU + Shift-bootable OLED .bin
docker build -t deluge-rethink-baremetal:local -f scripts/rethink/Dockerfile.baremetal scripts/rethink
docker run --rm -v "$PWD:/workspace:ro" deluge-rethink-baremetal:local bash /workspace/scripts/rethink/check_baremetal.sh /workspace
docker run --rm -v "$PWD:/workspace:ro" deluge-rethink-baremetal:local bash /workspace/scripts/rethink/check_qemu_baremetal.sh /workspace
docker run --rm -v "$PWD:/workspace:rw" deluge-rethink-baremetal:local bash /workspace/scripts/rethink/build_deluge_oled_bin.sh /workspace /workspace/build-oled
```

## Key Documents

- [Core-first overview & current status](docs/rethink/README.md)
- [Scope & community feature disposition](docs/rethink/scope.md)
- [Domain architecture & ADR register](docs/rethink/architecture.md)
- [Roadmap](docs/rethink/roadmap.md) & [executable task queue](docs/rethink/tasks.json)
- [Layer 1](docs/rethink/core-layer1-complete.md), [Layer 2](docs/rethink/core-layer2-complete.md), [Layer 3](docs/rethink/core-layer3-complete.md), and [Layer 4](docs/rethink/core-layer4-complete.md) completion ledgers
- [Official 4.1.4 OLED parity matrix & BSP tidy-up status](docs/rethink/official_4_1_parity_matrix.md)
- [Quint formal concurrency & DMA proofs (7 models, 35,000 traces)](docs/rethink/formal/README.md)
- [Legacy deletion map](docs/rethink/legacy-deletion-map.md)
- [Manual on-Deluge QA suite (`00-sd-backup-and-rollback` .. `04-midi-cv-and-persistence`)](docs/rethink/qa/00-sd-backup-and-rollback.md)

## Hardware & Upstream Attribution

The [Deluge](https://synthstrom.com/product/deluge/) is built around a Renesas RZ/A1L (single Arm Cortex-A9 @ 400 MHz, 3 MB on-chip SRAM, 64 MB SDRAM, PIC button controller, and 7-segment numeric or OLED display) running bare-metal C/C++/assembly.

This repository is derived from [SynthstromAudible/DelugeFirmware](https://github.com/SynthstromAudible/DelugeFirmware) (baseline commit `2cd3091a`) and preserves its GPL-3.0-or-later licensing and source provenance.
