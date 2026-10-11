# Core-first Deluge fork

Status: accepted legacy baseline, reviewed sequencing contracts and portable composition/editing/performance/condition/repeated-edit/publication slices on `rethink/core-first`. Latest T017 passed independent 64/32-bit and native sanitizer gates plus read-only review at `84154e5e`: 133 core tests / 7208 checks plus isolated 3 allocation tests / 1652 checks per configuration; all five demos (7/7 ordinary CTest entries and seven direct sanitized binaries). No replacement firmware exists yet. Publication remains independently accepted under T013; bounded scheduling/backpressure is now independently accepted under T014. See [T014 invariants/results/limitations](core-t014.md).

This private fork prioritizes an elegant musical core and the original Deluge feature set before extensions. Upstream acceptance, maintaining every community feature, and keeping every intermediate firmware playable are **not** constraints. Testable behavior, honest evidence, and real hardware limits are constraints.

## Read in order

1. [Scope and community feature disposition](scope.md)
2. [Domain architecture and vocabulary](architecture.md)
3. [Manual-derived behavioral specification](behavior.md), [reviewed sequencing research](sequencing-research.md), [actionable contract records](sequencing-contracts.json)
4. [Autonomous Pi development harness](agent-harness.md), [implemented supervisor runbook](harness-runbook.md)
5. [Roadmap and executable task queue](roadmap.md), [tasks.json](tasks.json)
6. [Source register](sources.md)
7. Earlier [codebase review](../dev/codebase_review.md)

The earlier review optimized for upstream-friendly incremental work. These documents supersede that strategy: build a parallel replacement core, use legacy code as an adapter/oracle, then delete superseded paths.

## Decisions already made

- Original **official 4.x** musical capabilities are the provisional target. Both the numeric 4.0 and OLED 4.1 guidebooks were selectively inspected; physical gestures/diagrams remain only partially verified. Historical source release equivalence remains unverified.
- This is not a return to the first shipping Deluge. Official 4.x already includes substantial sequencing, sampling, synthesis, MPE, looping, automation and arrangement behavior.
- New code stays C++ with C/assembly at hardware boundaries. Python is retained for build/harness tooling. Initially use Pi subprocesses rather than adding an SDK/npm application.
- Community features are not carried into the replacement merely because they exist in this checkout. Community correctness fixes and useful infrastructure may be retained.
- Host composition/editing/performance tests are the first milestone, not a bootable hardware rewrite.
- The agent may make reversible design decisions without asking. Record uncertainties and proceed with an explicit provisional choice; do not invent source evidence.
- Automatic flashing, remote publishing, and exposing the host filesystem are not required for hands-off software development.

## Working layout (core/tests created under T003; other targets proposed)

```text
src/core/                 composition, editing, performance; portable C++
src/audio/                patch/voice/rendering; explicit state and buffers
src/adapters/             legacy bridge, codecs, platform/device integration
tests/core/               host behavior/property/trace tests
 docs/rethink/            scope, decisions, evidence, task graph
.pi/prompts/              reusable agent role prompts
scripts/rethink/          deterministic planning/validation tooling
```

Do not relocate the legacy tree wholesale. Add meaningful new targets and migrate ownership, not just filenames.

## Current validation evidence

At checkout `2cd3091a`, six existing CppSpec CTest drivers passed on Windows/MinGW GCC 13.1. The full UnitTests build stopped because that local library lacks `<print>`; CI uses GCC 14. This is historical evidence.

The [T001 legacy baseline ledger](baseline-t001.md) records a fresh rerun at `e2f5bdee` with the existing immutable CppSpec pin: all nine existing host CTest entries passed with GCC/libstdc++ 14, including UnitTests and the two 32-bit targets. Both 32/64-bit `<cerrno>`/`<print>` probes passed. The pinned host environment now includes `linux-libc-dev:i386`; no header workaround was needed (the earlier workaround is historical evidence only). QEMU remains not-run; separate debug/release firmware configuration attempts were blocked by the missing DBT v22 toolchain, so compilation remains not-run. There is no coverage, timing, or physical-device baseline. T001 subsequently passed independent supervisor gates and read-only review at exact candidate `8ded7a7b`, then integrated. Worker-local results alone are not acceptance.

The planning checker can be run without model access:

```sh
python scripts/rethink/check_plan.py
python -m unittest discover -s scripts/rethink -p 'test_*.py'
```

T002 research passed structural/provenance gates and independent source review at exact candidate `7aa42a72`, then integrated. Its eight contracts distinguish official intent, historical defects and chosen fork policies; conditional-sustain enlargement is explicitly rejected rather than claiming unsupported preservation. This is not executable musical coverage. T003 now supplies an independent portable core target, checked clip/note values and finite-versus-sustained articulation; its [result ledger](core-t003.md) records separate worker and supervisor evidence. Independent gates ran 21 tests / 403 checks in each ABI, followed by read-only acceptance. This does not establish drone playback or firmware integration. T004 subsequently passed independent native/32-bit gates and read-only review at `755238e6`, then integrated. [Editing invariants/results](core-t004.md) cover private staging, explicit head/tail targets, owned reversible snapshots and stale/wrong-clip rejection. All 21 value tests remain, plus 12 editing tests: 33 tests / 554 checks per ABI. Audition mapping is fixture-only; wrapped clamp and production UI/history wiring remain deferred. T005 then passed independent two-ABI gates and read-only review at `cda605a7`, then integrated. [Forward playback results/policies](core-t005.md) document contiguous half-open windows, matching partitioned trace/final state, finite overlap identities, sustained lifetime and stop/restart. Each ABI ran 46 tests / 1044 checks plus the self-checking CoreEditPlay executable (two loops, six-event trace). At that checkpoint probability conditions, running edit publication, bounded RT buffers and device realization were deferred. T006 subsequently passed independent two-ABI gates and source review at `a4ede005`, then integrated. [Condition evaluation/results](core-t006.md) cover fresh-only exclusive/shared groups, prior-tick latching and complement priority, iteration, per-instance history/reset and conditional sustain. Each ABI ran 60 tests / 5168 checks plus the unchanged CoreEditPlay trace. Random tickets and consumption are explicit; no global RNG exists. Row loops/mutes, seek/publication, multiplication, bounded RT buffers and devices remain deferred. T007 then passed independent two-ABI gates and source review at `3af38476`, then integrated. [Captured-scope results/policies](core-t007.md) cover clip-specific locked intervals, ascending hidden-position planning, explicit IDs, property/deletion behavior, stale snapshot rejection and whole-gesture undo. Each ABI ran 70 tests / 5409 checks plus CoreEditPlay. Enabled sustained-note repetition is conservatively unsupported; ordinary disabled-scope sustain edits remain available. Metadata persistence, independent row loops and production interaction/history/publication are still deferred. The initial T001–T007 software milestone queue is integrated. Pre-publication mixed-pitch isolation established 71 tests / 5450 checks per ABI plus unchanged CoreEditPlay; T013's current result is recorded below. T010 bounded serial scheduling and the T011/T012 documentation-only successor commissioning are now integrated, not new musical coverage. The [batch result ledger](batch-t010.md) records 91 offline tests on Windows/Linux, independent source review, two exact-candidate live integrations and protected-harness repairs.

The first command checks planning consistency; the test command now also tests the bounded supervisor with fake processes and temporary Git repos. Neither validates firmware correctness. The supervisor supports one-task `run` and bounded serial `batch` invocations. Live commissioning T009 has passed independent review and integrated; T010–T012 passed offline fixtures and a two-task live batch with shared caps, exact-parent advancement and separate read-only reviews. Neither mode establishes reliable overnight/daemon operation. See the runbook for actual usage and limitations. Project prompts remain usable after Pi reload/trust.

T013 active snapshot publication/reconciliation is integrated under the protected [P015 fork contract](publication-contract.md). Its [accepted ledger](core-t013.md) records trusted 87-test / 5788-check results per ABI, unchanged CoreEditPlay and the new actual CoreLiveEditPlay delete/publication/undo trace, followed by read-only acceptance without findings. It preserves transport/history and existing voice promises separately from newly authored onsets. Resize, seek, row mutes, persistence, physical/device swapping and bounded real-time realization remain explicitly deferred. T014 now implements explicit scheduling-only event/sounding/due-tick limits and a real recording-sink backpressure demo under protected P016; trusted two-ABI evidence and separate read-only acceptance without findings are documented above. T015 now supplies [immutable bounded preparation and checked adoption](core-t015.md) under [P017](handoff-contract.md), with an actual atomic shell refusal/retry demo. Preparation/adoption leave current unchanged; complete authored/runtime guards precede returning a replacement proposal. T016 now establishes [selected allocation-failure and sanitizer validation](core-t016.md) under [P018](allocation-validation-contract.md): 18 owning API fixtures, 147 actual observed-ordinal failures per configuration (441 across three), complete state/cleanup/control-equivalent retry assertions, fresh ordinary two-ABI builds and independently controlled native ASan/UBSan/LSan runs. Trusted gates and separate review accepted the exact candidate without findings; no production defect reproduced. This is not exhaustive coverage, allocation-free RT or device readiness. T017 independently implements [head-only transport reposition](core-t017.md) under [P019](reposition-contract.md): distinct checked musical destination/default-zero anchor, old ownership releases, fresh activation/history reset and mapped iteration/publication/horizons. Nonzero musical phase works at physical zero; historical late-note chase/full seek parity remains explicitly deferred. Exact candidate `84154e5e` passed seven-target/two-ABI/native-sanitizer gates and independent review without findings: 19 fixtures / 153 actual failure points per configuration; all existing test/demo sources preserved. Next musical scope should investigate bounded late-note resumption as a separate explicit operation, including occurrence identity for overlapping tails and conditional/history policy; no such task is queued yet. Total CPU/allocation/RT, bounded stop/publication, external sink transactions and device readiness remain unproven.
