# Roadmap and task policy

Machine-readable queue: [tasks.json](tasks.json). This is the initial backlog. T008 is bootstrapped by the current development session; T009 commissions one live task, T001 establishes the real baseline, and T010 extends the loop to bounded batches. Runtime agent completion is recorded separately under `.agent-runs/state.json`.

## Milestones

### M0 — reliable environment and behavioral evidence

Run existing host/32-bit/QEMU tests with an appropriate C++23 library, compile debug/release firmware, establish reproducible dependencies and gather a small original-song fixture corpus. Finish official behavior source comparison, including classic manual and historical source. Record gaps rather than waiting for hardware access.

### M1 — host musical kernel

Create a CMake target isolated from legacy hardware/GUI. Implement note/clip/loop values, edit transactions and undo, deterministic scheduled event traces, sustained loop notes, original probability conditions and cross-screen edit planning. First integration executable constructs/edits/plays a one-bar composition to an event sink.

M1 is not a synth, full arranger, or bootable replacement. Its architecture and semantics should already support those additions without universal context objects.

T003–T007's initial host kernel and T010–T012's bounded serial harness are integrated. T013 extends M1 with functional cursor-boundary live snapshot publication before device realization: [P015 contract](publication-contract.md). It preserves phase/history, reconciles old sounding ownership and aligns future onsets without seek/resize/row/device scope. T013 is now independently accepted at `be5325e3`: 87 tests / 5788 checks per ABI and both demos. CoreLiveEditPlay exercises an actual edit/publication/undo trace while retaining the earlier CoreEditPlay. T014 now scopes bounded event/output backpressure and failure semantics under [P016](scheduling-limits-contract.md): explicit event/sounding/due-tick caps and atomic prefix retry. It is independently accepted at `b578b687`: 105 tests / 6201 checks per ABI and all three demos, 4/4 CTest entries. T015 now scopes prepare/adopt event handoff under [P017](handoff-contract.md): immutable bounded proposals, full value staleness guards and an actual atomic shell refusal/retry demo. It is independently accepted at `a9efa3b5`: 119 tests / 6895 checks per ABI and all four demos, 5/5 CTest entries. It does not claim a general sink transaction. T016 is independently accepted at `86812aed` under [P018](allocation-validation-contract.md): 18 selected-fixture allocation sweeps, 147 observed failures per configuration (441 across three), unchanged 119 core tests / 6895 checks plus isolated 2 / 1530, all six ordinary targets in both ABIs and all six direct native sanitized binaries. Tool controls independently verify active ASan/UBSan/LSan; production/old-test/demo sources unchanged. Selected ordinal exhaustion is not all-input/path coverage. T017 is independently accepted at `84154e5e` under [P019 head-only reposition](reposition-contract.md): separate musical/physical anchors, owned release/new activation/reset, mapped iteration/horizons/publication and complete prepared guards. 133 core tests / 7208 checks plus isolated 3 / 1652, all seven ordinary/native-sanitized targets and 19 fixtures / 153 actual ordinal failures per configuration passed. All previous test/demo sources remain. Full historical seek/late-note chase is not this scope; T018 now independently implements [P020](resumption-contract.md) Always late-note resumption at `bf7f046e`: 142 / 7471 core, isolated 4 / 1910, eight normal/native-sanitized targets and 20 fixtures / 167 actual faults per configuration; conditional chasing remains explicitly unsupported. T019 accepted at `833d5ba9` under [P021](codec-contract.md): 149/99746 core, isolated6/1982, nine targets/22reports/170faults each configuration; native authored persistence, not official import. Review-required injection-scope repair separately retained. T020 is accepted at `1eb9e0c3`:156/109983core,7/2010allocation,ten targets/23reports/171faults each; explicit rational sample clock. T021's [renderer](core-t021-blocked.md) is BLOCKED/UNACCEPTED: source review rejected quadratic paths, repair was interrupted by provider errors/unreported failed-call billing. Zero-model operator fresh eleven-target/24-report gates pass on retained repaired snapshot, but independent re-review and provider/budget resolution still required; no merged renderer or audible/RT parity. Known campaign reported spend $2.8622404, not actual ceiling exhaustion. These milestones are not allocation-free RT or device readiness. Physical block-boundary swapping and real-time capacities remain M4, not implied by portable publication.

### M2 — offline synthesis and official persistence import

Reuse selected proven DSP through explicit patch/voice/render interfaces. Import representative official songs/presets through DTO validation. Resolve clip-versus-track patch parameter ownership with evidence. Offline renders and source-linked fixtures are the acceptance evidence.

### M3 — original performance/workflow breadth

Sections, session row launch, arranger regions/transitions, original arpeggiator/scales/automation, MIDI/MPE/CV/clock, media/recording/looping. Each is a bounded slice with explicit scope, not one task to port everything.

### M4 — device realization and deletion

Attach scheduler/sample/media/display/device adapters, publish live edits safely and measure hardware deadlines. Support both UI variants as adapters. Delete legacy responsibility paths as replacement ownership becomes complete.

### M5 — extensions only after a coherent core

Reconsider desired community/custom features in terms of clean extension points. No plugin framework until an actual extension demonstrates a useful requirement.

## Priority change from the first review

JSON bugs are real but SysEx file-management is not the main goal. Record them and optionally fix in a bounded independent task; they should not displace the musical-kernel milestone. The debug helper loop defect is cheap to test/fix if active work touches ModelStack, but redesign should not get trapped polishing legacy mechanisms.

## Task sizing and completion

Each queue item has dependencies, deliverables and verifiable acceptance. Aim for one independent session + at most two repairs. Split any item too large for that. Planning/schema changes are separate from implementing their consumers. Preserve failed worktrees/logs until summarized.

Done means accepted at an exact revision after deterministic validation and independent review. It never means only “agent says implemented”. A task can complete host behavior with `hardware-unverified`; it cannot claim device correctness.

The initial supervisor task is an implementation project in its own right, with fake-process tests before spending model budget. Its bounded implementation now exists; see the runbook. Do not confuse passing synthetic workflow tests with live commissioning, full firmware validation, or an overnight scheduler.
