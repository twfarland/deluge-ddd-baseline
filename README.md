# Deluge DDD Baseline (`rethink/core-first`)

An independent, core-first, Domain-Driven Design (DDD) redesign of the [Synthstrom Audible Deluge](https://synthstrom.com/product/deluge/) firmware.

> **Status:** Early architectural replacement — **no bootable/flashable replacement firmware exists yet.** If you want firmware to install on your Deluge today, use the [Deluge Community Firmware](https://delugecommunity.com/) or official Synthstrom Audible releases.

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
  ui/                     Semantic gesture interpreter & OLED / 7-segment numeric view models
tests/core/               Deterministic host, allocation-failure, zero-alloc RT & ARMv7-A/QEMU tests
docs/rethink/             Scope, ADRs, behavioral contracts, roadmaps, ledgers, and task queue
scripts/rethink/          Plan consistency checker, Docker/ARM verification scripts, harness tests
src/deluge/               Untouched legacy firmware tree (reference / adapter oracle until replaced)
```

## Current Progress

All **42 / 42** tasks across Layers 1, 2, and 3 (`T001`–`T042`) are `integrated`. Against the full goal of a bootable, playable official-4.x-class replacement baseline (**~75–80% overall**):

| Layer | Progress | Summary |
|---|---:|---|
| **Layer 1 — DDD Core & Sequencing (`src/core`)** | **100%** | Complete zero-legacy C++23 domain core (`102.5 KiB` `-Os` / `168.5 KiB` `-O3`, `0 B` `.bss` on ARMv7-A Cortex-A9/NEON). Passes 64-bit, 32-bit, ASan/UBSan/LSan, zero-alloc RT checks, and ARMv7-A/`qemu-arm`. See [core-layer1-complete.md](docs/rethink/core-layer1-complete.md). |
| **Layer 2 — Persistence, I/O & Semantic UI (`src/adapters`)** | **100%** | Complete official 4.x XML song/preset importer & exporter (`CORE-002` preset exclusion, `<arrangement>` round-trip, numeric entities), bidirectional MIDI/MPE/CV/24-PPQN clock adapters + `LiveRecorder` bridge, and full OLED + classic 7-segment numeric Session/Arranger/Clip/Kit UI flows. See [core-layer2-complete.md](docs/rethink/core-layer2-complete.md). |
| **Layer 3 — Audio DSP, Effects & Sample Media (`src/audio`, `src/adapters/media`)** | **100%** | Complete zero-allocation stereo Subtractive (dual osc/ADSR/LFO + 16-route ModMatrix + TPT SVF), original 4.x 2-op FM (no DX7), multi-frame Wavetable, Stereo FX rack (PingPong/Analog/Digital Delay, Chorus/Flanger/Phaser, Reverb, 2-band EQ/Sat/Bitcrush/Decimate, non-automatable Stutter), StereoMasterMixer, LRU `ClusterSampleCache`, Multisample/Kit (`Cut`/`Once`/`Loop`/OLA `Stretch`), and `AudioClipLooper` (`26.0 KiB` + `3.4 KiB` `-Os`, `0 B` `.bss`, `18/18` CTest including `CoreLayer3Play`). See [core-layer3-complete.md](docs/rethink/core-layer3-complete.md). |
| **Layer 4 — Bare-Metal RZ/A1L Bring-Up & Legacy Deletion** | **~5–10%** | ARMv7-A/QEMU user-mode execution verified; bare-metal `arm-none-eabi-g++` (DBT v22) linking, physical hardware bench timing (`hardware-unverified`), and deleting superseded `src/deluge/` paths remain. |

## Verification

```sh
# Plan consistency & harness tests (host Python)
python scripts/rethink/check_plan.py
python -m unittest discover -s scripts/rethink -p "test_*.py"

# 64-bit Debug, 32-bit Debug, and 64-bit ASan/UBSan/LSan (Docker GCC 14)
docker build -t deluge-rethink:local -f scripts/rethink/Dockerfile scripts/rethink
docker run --rm -v "$PWD:/workspace:ro" deluge-rethink:local bash /workspace/scripts/rethink/check_host.sh /workspace

# ARMv7-A Cortex-A9/NEON cross-compile, footprint, and qemu-arm tests
docker build -t deluge-rethink-arm:local -f scripts/rethink/Dockerfile.arm scripts/rethink
docker run --rm -v "$PWD:/workspace:ro" deluge-rethink-arm:local bash /workspace/scripts/rethink/check_arm.sh /workspace
```

## Key Documents

- [Core-first overview & current status](docs/rethink/README.md)
- [Scope & community feature disposition](docs/rethink/scope.md)
- [Domain architecture & ADR register](docs/rethink/architecture.md)
- [Roadmap](docs/rethink/roadmap.md) & [executable task queue](docs/rethink/tasks.json)
- [Layer 1 completion ledger](docs/rethink/core-layer1-complete.md)

## Hardware & Upstream Attribution

The [Deluge](https://synthstrom.com/product/deluge/) is built around a Renesas RZ/A1L (single Arm Cortex-A9 @ 400 MHz, 3 MB on-chip SRAM, 64 MB SDRAM, PIC button controller, and 7-segment numeric or OLED display) running bare-metal C/C++/assembly.

This repository is derived from [SynthstromAudible/DelugeFirmware](https://github.com/SynthstromAudible/DelugeFirmware) (baseline commit `2cd3091a`) and preserves its GPL-3.0-or-later licensing and source provenance.
