# Roadmap and task policy

Machine-readable queue: [tasks.json](tasks.json). **Current state:** **47 / 50 tasks integrated** across Layers 1–4 (`T001`–`T047`, 100% complete through bare-metal RZ/A1L ELF link, SD safety sandbox/CLI, zero-alloc SPSC shell, 10,000-block soak battery, and manual QA scripts `00`–`04`); **Layer 5 (`T048`–`T050`)** is `pending` for physical on-Deluge driver bring-up, hardware QA sign-off, and post-QA legacy deletion. Runtime agent completion is recorded separately under `.agent-runs/state.json`.

## Milestones

### M0 — reliable environment and behavioral evidence

Run existing host/32-bit/QEMU tests with an appropriate C++23 library, compile debug/release firmware, establish reproducible dependencies and gather a small original-song fixture corpus. Finish official behavior source comparison, including classic manual and historical source. Record gaps rather than waiting for hardware access.

### M1 — host musical kernel

Create a CMake target isolated from legacy hardware/GUI. Implement note/clip/loop values, edit transactions and undo, deterministic scheduled event traces, sustained loop notes, original probability conditions and cross-screen edit planning. First integration executable constructs/edits/plays a one-bar composition to an event sink.

M1 is not a synth, full arranger, or bootable replacement. Its architecture and semantics should already support those additions without universal context objects.

T003–T007's initial host kernel and T010–T012's bounded serial harness are integrated. T013 extends M1 with functional cursor-boundary live snapshot publication before device realization: [P015 contract](publication-contract.md). It preserves phase/history, reconciles old sounding ownership and aligns future onsets without seek/resize/row/device scope. T013 is now independently accepted at `be5325e3`: 87 tests / 5788 checks per ABI and both demos. CoreLiveEditPlay exercises an actual edit/publication/undo trace while retaining the earlier CoreEditPlay. T014 now scopes bounded event/output backpressure and failure semantics under [P016](scheduling-limits-contract.md): explicit event/sounding/due-tick caps and atomic prefix retry. It is independently accepted at `b578b687`: 105 tests / 6201 checks per ABI and all three demos, 4/4 CTest entries. T015 now scopes prepare/adopt event handoff under [P017](handoff-contract.md): immutable bounded proposals, full value staleness guards and an actual atomic shell refusal/retry demo. It is independently accepted at `a9efa3b5`: 119 tests / 6895 checks per ABI and all four demos, 5/5 CTest entries. It does not claim a general sink transaction. T016 is independently accepted at `86812aed` under [P018](allocation-validation-contract.md): 18 selected-fixture allocation sweeps, 147 observed failures per configuration (441 across three), unchanged 119 core tests / 6895 checks plus isolated 2 / 1530, all six ordinary targets in both ABIs and all six direct native sanitized binaries. Tool controls independently verify active ASan/UBSan/LSan; production/old-test/demo sources unchanged. Selected ordinal exhaustion is not all-input/path coverage. T017 is independently accepted at `84154e5e` under [P019 head-only reposition](reposition-contract.md): separate musical/physical anchors, owned release/new activation/reset, mapped iteration/horizons/publication and complete prepared guards. 133 core tests / 7208 checks plus isolated 3 / 1652, all seven ordinary/native-sanitized targets and 19 fixtures / 153 actual ordinal failures per configuration passed. All previous test/demo sources remain. Full historical seek/late-note chase is not this scope; T018 now independently implements [P020](resumption-contract.md) Always late-note resumption at `bf7f046e`: 142 / 7471 core, isolated 4 / 1910, eight normal/native-sanitized targets and 20 fixtures / 167 actual faults per configuration; conditional chasing remains explicitly unsupported. T019 accepted at `833d5ba9` under [P021](codec-contract.md): 149/99746 core, isolated6/1982, nine targets/22reports/170faults each configuration; native authored persistence, not official import. Review-required injection-scope repair separately retained. T020 is accepted at `1eb9e0c3`:156/109983core,7/2010allocation,ten targets/23reports/171faults each; explicit rational sample clock. T021's [renderer](core-t021-blocked.md) is BLOCKED/UNACCEPTED: source review rejected quadratic paths, repair was interrupted by provider errors/unreported failed-call billing. Zero-model operator fresh eleven-target/24-report gates pass on retained repaired snapshot, but independent re-review and provider/budget resolution still required; no merged renderer or audible/RT parity. Known campaign reported spend $2.8622404, not actual ceiling exhaustion. These milestones are not allocation-free RT or device readiness. Physical block-boundary swapping and real-time capacities remain M4, not implied by portable publication.

### M2 — RT boundary, real toolchain, official import, and DSP bridge

Close `T021` (offline sine/ADSR proof) cleanly, then **stop single-clip M1 micro-slicing** and pivot to early de-risking vertical slices (see ADR A022 in [architecture.md](architecture.md)):

1. **Toolchain & ARM cross-compile (`T022`):** Close the M0 firmware/ARM gap by compiling `src/core` for the ARMv7-A target and recording code size plus legacy firmware build status.
2. **Allocation-free RT step boundary (`T023`):** Establish a zero-allocation steady-state audio/schedule/render step (caller-owned fixed-capacity buffers, verified with 0 observed allocations) *before* expanding to multi-track/kit/arranger, retiring the M4 RT/SRAM cliff early.
3. **Multi-track Project/Kit/Session kernel (`T024`):** Expand `src/core` from one pitched clip to `Project`, `Track`, `Clip` alternatives, Kit/independent row loops, and Section launch on top of the RT-bounded model.
4. **Official 4.x XML import & fixture corpus (`T025`):** Build an anti-corruption persistence importer (`src/adapters/persistence`) over representative official 4.x songs/presets, resolving clip-versus-track patch parameter ownership with evidence and explicitly diagnosing unsupported community fields.
5. **Real DSP adapter vertical slice (`T026`):** Reuse proven legacy DSP through explicit `src/audio` patch/voice/render interfaces and render an imported official clip offline to PCM, rather than rewriting synths from scratch.

### M3 — original performance/workflow breadth (cohesive vertical slices)

Deliver remaining official 4.x musical capabilities in coarser, end-to-end slices rather than single-getter micro-tasks:

- **Musical expression (`T027`):** Horizontal clip shift/wrap (`CORE-005`), original automation (`CORE-010`), Euclidean row generation (`CORE-011`), original arpeggiator, and scales.
- **Arrangement, I/O, and media (`T028`):** Arranger timeline/regions/transitions, MIDI/MPE/CV/clock adapter contracts, and audio-clip/recording/looping media boundaries.

### M4 — device realization, bare-metal readiness, and physical on-Deluge bring-up

Split cleanly into **Layer 4 (Pre-Hardware Bare-Metal Readiness & Safety, `T043`–`T047`, 100% `integrated`)** and **Layer 5 (Physical On-Deluge Bring-Up, Manual QA & Legacy Deletion, `T048`–`T050`, `pending`)** per ADR A024:

- **Layer 4 (`T043`–`T047`, COMPLETE):** Bare-metal `arm-none-eabi-g++` 14.2.1 Cortex-A9/VFPv3/NEON RZ/A1L ELF linking (`175,036 B .text`, 0 B `.bss` in all 7 libraries), `/DELUGE_DDD/` SD write-sandbox + host `sd_backup.py` SHA-256 backup/verify/stage/restore CLI, `DelugeApplicationShell` with zero-alloc SPSC main-loop→audio-ISR handoff, `CoreLayer4Battery` 10,000-block soak (`19/19` CTest), `legacy-deletion-map.md`, and manual on-Deluge QA scripts `docs/rethink/qa/00`–`04`. See [core-layer4-complete.md](core-layer4-complete.md).
- **Layer 5 (`T048`–`T050`, PENDING — physical hardware required):** Wire concrete RZ/A1L peripheral drivers (I2S SSI DMA, PIC matrix, OLED/7-seg, UART/USB MIDI, DAC CV/Gate, FatFs SD-sandboxed backend) into a Shift-bootable `.bin`, execute manual QA scripts `00`–`04` on physical hardware (measuring real 400 MHz WCET < 2.90 ms and 30-minute soak), and delete superseded `src/deluge/` paths per [legacy-deletion-map.md](legacy-deletion-map.md).

### M5 — extensions only after a coherent core

Reconsider desired community/custom features in terms of clean extension points. No plugin framework until an actual extension demonstrates a useful requirement.

## Priority change from the first review

JSON bugs are real but SysEx file-management is not the main goal. Record them and optionally fix in a bounded independent task; they should not displace the musical-kernel milestone. The debug helper loop defect is cheap to test/fix if active work touches ModelStack, but redesign should not get trapped polishing legacy mechanisms.

## Task sizing and completion

Each queue item has dependencies, deliverables and verifiable acceptance. Aim for one independent session + at most two repairs. Split any item too large for that. Planning/schema changes are separate from implementing their consumers. Preserve failed worktrees/logs until summarized.

Done means accepted at an exact revision after deterministic validation and independent review. It never means only “agent says implemented”. A task can complete host behavior with `hardware-unverified`; it cannot claim device correctness.

The initial supervisor task is an implementation project in its own right, with fake-process tests before spending model budget. Its bounded implementation now exists; see the runbook. Do not confuse passing synthetic workflow tests with live commissioning, full firmware validation, or an overnight scheduler.
