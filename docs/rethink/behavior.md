# From manual to executable behavior

## Why the manual matters

Yes: the official guidebook is an excellent source of UX contracts and musical edge cases. Code explains implementation; the manual helps explain what a user thinks the device does. Use both, but do not let current community behavior silently redefine the original instrument.

The guidebook also prevents simplistic redesigns. It documents linked probability decisions, sustained drone notes, clip-specific cross-screen scope, and song/preset differences. A conventional piano-roll model with independent note probabilities would miss these.

## Specification layers

1. **Gesture contract:** physical input + editor state → command; semantic pad/LED/display output.
2. **Editing contract:** command → valid musical change + undo result.
3. **Performance contract:** authored data + time/iteration/random inputs → ordered event trace.
4. **Audio contract:** events + patch/state → audio; deterministic fixed-point tests and documented floating tolerances.
5. **Persistence contract:** save/load/import → equivalent selected musical meaning.
6. **Device contract:** measured timing, SD/DMA behavior, actual MIDI/CV/audio/display output.

Most testing should happen below physical hardware. Semantic UI tests assert which pads are heads/tails and which command a gesture emits, not a screenshot for every font pixel. View mode, transport mode, selection and modifiers must all be represented in gesture fixtures.

## Initial source-linked scenario register

Entries below describe full behavioral scenarios, not blanket acceptance claims. T003 now has **partial value-model coverage only** for CORE-003/CORE-004 in `tests/core/composition_test.cpp`: one authored onset/tail, checked aggregate boundaries and explicit finite-versus-sustained articulation. Fresh T003 input-contract repair worker CTest runs passed on GCC 14 in both 64/32-bit Debug builds (21 tests, 403 checks each, including compile-time factory input contracts and supported byte-integer boundary tests); see [the exact evidence and invariants ledger](core-t003.md). At T003, gesture/rendering and drone playback/release/no-retrigger coverage were **not implemented**; value tests do not prove drone playback. T005 now adds partial Always-only host performance coverage below, not gesture/device or full release parity. PDF citations refer to OFFICIAL-OLED-4.1 in [sources.md](sources.md). T002 researched all eight sequencing scenarios against both official guidebooks and historical source: [sequencing-research.md](sequencing-research.md) records evidence, discrepancies and normative policies P004/P006–P009/P012–P014; [sequencing-contracts.json](sequencing-contracts.json) is the actionable handoff. These policies resolve implementation-blocking choices but are not firmware equivalence or musical-test evidence. Independent supervisor review remains pending. The selective input-pack refresh verified the now-supplied historical `functions.cpp` codec and refreshed manifest provenance without changing the eight normative policies or claiming executable coverage. Add exact test paths/results as implemented.

| ID | Behavior / proposed test | Source and confidence |
|---|---|---|
| CORE-001 | Step entry creates a pitched note; toggling the head removes it; undo/redo restores semantic state | PDF 46 / printed 40, step recording; explicit |
| CORE-002 | Synth/kit preset save excludes note patterns; project save preserves them | PDF 46–47 / printed 40–41; explicit |
| CORE-003 | Holding start/end pads creates one note with head/tail rendering, not a series of onsets | PDF 46, 54 / printed 40, 48; explicit |
| CORE-004 | Explicit sustained-loop articulation sounds across boundaries without retrigger; release once on stop/deactivation/mute/removal/seek or active pitch/articulation change | Both manuals PDF 54 / printed 48; sustain explicit; P004 release policy inferred; historical CUT/stretch exceptions handled explicitly in adapters |
| CORE-005 | Horizontal clip shift wraps positions and moves notes/automation by zoom-dependent steps | PDF 55 / printed 49; explicit; exact tail/automation wrap cases need characterization |
| CORE-006 | Clip-keyed editor scope captures a tick interval; zoom does not change it; corresponding edits form one atomic undoable transaction | Both manuals PDF 68–69 / printed 62–63; interval lock explicit; P006 covers persistence, resize and collision policy |
| CORE-007 | Fresh same-tick probabilities totaling 100 select exactly one member, overriding same-percentage sharing; other condition alternatives are nonmembers | Both manuals PDF 70 / printed 64; exact membership P007 inferred; historical raw-byte veto differs deliberately; source-linked investigation complete, dynamic characterization not-run |
| CORE-008 | Latched percentage reads prior absolute-tick per-instance history or uses a shared cold-start fallback; explicit complement/commit/reset rules | Both manuals PDF 70 / printed 64; dot versus OLED LATCHING explicit; P008 resolves unspecified reset and conflict rules, excluding historical overwrite/initialization risks |
| CORE-009 | N-of-M uses zero-based clip/independent-row index; forward integer multiplication preserves finite-note N-of-M traces by exact congruence reduction; extend only Always sustains, reject conditional-sustain multiplication atomically | Both manuals PDF 67, 71 / printed 61, 65; intent explicit; historical bytes 21–55 investigated; P009 defines finite-note transform, not legacy approximation; P009-S explicitly limits sustain multiplication and requires rejection/unchanged-state fixtures |
| CORE-010 | Delete/copy/paste automation acts on the selected parameter/time region and is reversible; original stutter is not automatable | PDF 75 / printed 69; explicit; reject community-expanded stutter parity |
| CORE-011 | Euclidean row generation uses event count, row length and rotation; rows can have different lengths | PDF 76–77 / printed 70–71; explicit; particular rotation convention needs reference trace |
| CORE-012 | Head/tail/held-extension gestures are distinct; held step selection auditions only while stopped; dedicated audition works while running | Both manuals PDF 46–48, 54 / printed 40–42, 48; stopped-only step audition corroborated by historical InstrumentClipView::getVelocityForAudition; P012 separates sequenced late-start from audition |
| CORE-013 | View navigation alone preserves active mode; stopped start uses view plus clip-entry context; explicit launches/scheduled transitions can override mode | Both manuals PDF 171 / printed 165, synchronising playback; historical PlaybackHandler corroborates; P013 retains original override semantics beyond community restart summary |
| CORE-014 | Original authored condition is one of always/fresh percent/latched percent/N-of-M, not combined probability+iteration+fill | Both manuals PDF 70–71 / printed 64–65 and historical single-byte branches; community register identifies fill c1.0, not-fill c1.1 and combined/custom iteration c1.3; P014 defers them |
| CORE-015 | Active snapshot publication at cursor preserves phase/history, reconciles sounding ownership and schedules new heads only at future eligible occurrences | [P015 publication contract](publication-contract.md); explicit reversible fork policy, not verified exact official live-edit parity; T013 host coverage below, independently accepted at `be5325e3` |
| CORE-016 | Caller-bounded scheduling exhausts event/sounding/due-tick capacity atomically, including silent condition groups; successful prefix retries preserve trace/history | [P016 scheduling-limits contract](scheduling-limits-contract.md); explicit host backpressure fork policy, not RT/device proof; T014 host coverage below, independently accepted at `b578b687` |
| CORE-017 | Prepared bounded playback leaves current unchanged; complete value guards validate replacement; an atomic shell offer may refuse/retry before adoption and ticket advancement | [P017 handoff contract](handoff-contract.md); explicit host fork policy, not arbitrary sink rollback or concurrent exactly-once proof; T015 host coverage below, independently accepted at `a9efa3b5` |
| CORE-018 | Selected owning API calls preserve complete inputs and unwind intermediates at each observed allocation failure; successful retry remains control-equivalent | [P018 allocation validation](allocation-validation-contract.md); host validation corpus, not original musical semantics or exhaustive paths; T016 independently accepted at `86812aed` |
| CORE-019 | Head-only reposition releases old ownership, resets history under a fresh activation and maps an explicit musical destination independently of physical event time | [P019](reposition-contract.md); classic 4.0 PDF 41/165/171 supports nonzero playback starts; reset/clock/horizon/head-only choices are explicit fork policy, late-note chase parity deferred; [T017 worker implementation/evidence](core-t017.md) adds mapped scheduling/publication, atomic owned releases, 14 focused tests and actual CoreRepositionPlay; trusted gates/review/integration pending |

## T004 editing coverage (worker evidence; acceptance pending)

`tests/core/editing_test.cpp` implements semantic CORE-001 enter/head-toggle/delete and undo/redo restoration; partial CORE-003/CORE-012 head/tail targeting, one-onset tail shortening, head extension and next-authored-onset clamp. It also tests stale/wrong-identity rejection, collision/overflow failures, whole-transaction rejection, immutable input and owned snapshots, and conditional sustain shortening/undo without duration-equality inference. All 21 T003 tests and compile-time invariants remain unchanged.

The CORE-012 recording-effects test uses an explicitly **fixture-only shell mapping**: held selection delegates audition only while stopped; ordinary running step edits do not audition; dedicated audition delegates in either state. This is not production interaction or physical UI. P004 sustain playback/release, timing/quick-tap interpretation, wrapped gestures, cross-screen repetition, publication/late-start and full UI remain not implemented.

Fresh worker GCC 14.2.0 C++23 Debug builds in both `-m64` and `-m32` passed CoreTests: **33 tests / 554 checks each**, 0 ignored/filtered, 1/1 CTest entry (configure/build/test exit 0 each). Base revision `574532c14c5158e9b73d04e415ca62085a5ea470` plus uncommitted T004 files. See [exact commands, contracts, sources and limitations](core-t004.md). Supervisor gates/review/integration remain pending; no firmware/hardware or measured code-coverage claim.

## T005 forward performance coverage (worker evidence; acceptance pending)

`tests/core/performance_test.cpp` adds 13 runtime tests over owned clip-instance state and explicit 64-bit absolute time. Partial CORE-004 covers Always finite gates crossing windows/loops, same-pitch and multi-loop overlap with distinct event ownership, a drone starting once, deterministic release-before-onset at equal ticks, contiguous half-open partition invariance including final state, explicit empty/invalid windows, stop/deactivate/repeated stop and active/stopped restart with fresh identities. Checked time overflow rejects without partial runtime/output; all authored non-Always conditions are explicitly rejected at activation. Conditional sustain retries/probability execution remain T006.

`tests/core/edit_play.cpp` is the actual **CoreEditPlay executable and CTest entry**: enter finite+sustained notes, edit length, undo/redo, two forward loops to a shell recording sink, then stop, asserting a six-event expected trace and final ownership. This demonstrates CORE-001 editing values reaching real host performance, not production UI, audition or active-edit publication. Running snapshot publication/reconciliation is explicitly deferred; mute/removal/seek/pitch/articulation-change release and sample CUT/stretch adapters remain unimplemented. This does not claim full P004 release parity or audible/device behavior.

Worker GCC 14.2.0 C++23 Debug builds in both `-m64` and `-m32` passed **CoreTests: 46 tests / 1044 checks** (all 33 preexisting runtime tests and compile-time guards retained), plus CoreEditPlay: **2/2 CTest entries**, configure/build/test exit 0 each. Base `37258db152fd70e1fe73ed5f8ec7d53c3018f803` plus uncommitted T005 files. See [contracts, exact commands/results and limitations](core-t005.md). Supervisor gates/review/integration remain pending. Host vectors/state staging allocate; no real-time/event-capacity claim, quantitative coverage, firmware or hardware verification.

## T006 authored-condition coverage (worker evidence; supervisor acceptance pending)

`tests/core/condition_test.cpp` now executes P007/P008/P009/P014 in the real forward player and a functional evaluator with explicit ticket scripts and iteration/history inputs. CORE-007 has host coverage for all 20 exclusive tickets in duplicate/mixed weighted groups, shared outcomes, stable pitched-lane/identity ordering and nonmember precedence. CORE-008 has cold/known/complement/p50 latch coverage, same-tick snapshot, direct conflicts, fresh-over-fallback, exact draw order/consumption, loop persistence, independent instances and stop/restart reset. Seek/publication/project-shell reset and view/patch nonreset commands remain unimplemented. CORE-009 has all 35 N-of-M alternatives using zero-based clip repeats, but **no independent row loops, multiplication or codec**. CORE-014 retains only mutually exclusive original authored alternatives, not community combined/fill semantics; import diagnostics remain future adapter work.

Partial CORE-004 now includes conditional fresh/latched/iteration drone retries, then no draws/evaluation/retrigger while sounding. Every two-way split and unit-window replay matches unsplit trace, final runtime/history and ticket consumption. Invalid tickets, shortage, invalid batch history/identity and time overflow reject atomically. The formerly unsupported-condition test was intentionally updated to capability coverage; Always/model/edit tests and CoreEditPlay's six-event self-check remain.

Worker-local GCC 14.2.0 C++23 Debug `-m64` and `-m32` builds each passed **60 tests / 5168 checks**, 0 ignored/filtered, plus unchanged self-checking CoreEditPlay: **2/2 CTest entries**, configure/build/test exit 0 each. Base `27100e3bb67e093682744412019c9972f008f7a0` plus uncommitted T006 files. Exact commands, earlier build failure/repair, invariants and remaining publication/seek/row/device/RT limits: [core-t006.md](core-t006.md). These are accepted fork policies, not proof of exact historical-release equivalence. Supervisor gates/review/integration are pending; firmware/hardware/audio not run and hardware-unverified.

## T007 cross-screen editing coverage (worker evidence; supervisor acceptance pending)

`tests/core/cross_screen_test.cpp` adds host CORE-006 coverage for owned clip-keyed Disabled/Enabled metadata, activation-span capture versus later zoom input, two-clip scope/edit isolation, deactivate/reactivate/resize, ascending nonzero modulo positions including hidden positions and partial final screens, explicit creation identities, missing correspondents, deletion and length/velocity/original-condition edits. Plans reuse T004 change sets: one undo restores all members; wrong/stale snapshot apply and replan reject. Collision/identity/count/overflow failures and unsupported enabled sustain edits yield no partial change set. All previous value/edit/performance/condition tests and CoreEditPlay remain unchanged.

Worker GCC 14.2.0 C++23 Debug `-m64` and `-m32` builds each passed **70 tests / 5409 checks**, 0 ignored/filtered, plus unchanged CoreEditPlay six-event trace: **2/2 CTest entries**, configure/build/test exit 0 each. Base `60c564e18eb37c874d09a5b4f391fb16505ed02d` plus uncommitted T007 changes. Exact commands/invariants/results: [core-t007.md](core-t007.md). CORE-006 remains **partial**: no persistence/save-load, independent row loops, production physical UI or live publication. Scope is editing metadata, not authored Clip or runtime player state. Enabled sustain repetition is explicitly unsupported; disabled ordinary sustain behavior remains. Firmware/device/audio not run; hardware-unverified. Supervisor owns independent gates/review/integration.

## T013 cursor-boundary publication coverage (independently accepted)

`tests/core/publication_test.cpp` adds 16 host tests under protected P015. Partial CORE-004 now includes active snapshot removal/pitch/articulation-kind releases, retained finite deadlines and sustain suppression; CORE-015 covers exact-cursor active publication, owned snapshots, stale/identity/resize/stopped/overflow rejection, phase/history/activation preservation without condition draws, checked future-head alignment/horizons and publication-boundary partition invariance. `tests/core/live_edit_play.cpp` adds self-checking CoreLiveEditPlay: T004 delete/undo, publication twice at one cursor, forward scheduling and stop assert a complete eight-event trace and final state. Existing CoreEditPlay and every prior core test remain unchanged.

Worker fresh GCC14 C++23 Debug 64/32-bit builds each passed **87 tests / 5788 checks** and both demos (**3/3 CTest entries**, configure/build/test exit 0). Exact revision, commands, P015 invariants and limits: [T013 ledger](core-t013.md). Separate trusted fresh two-ABI gates corroborated these counts and all three registrations at exact candidate `be5325e3d1d1c979e2c4cfb17aa1e10aef847aa5`; independent read-only review accepted without findings, then the parent verified and integrated that exact commit in bounded batch `20261011T001155Z-87902cad`. This is accepted fork-policy host behavior, not historical parity. Seek, resize, mute/rows, audio/device wiring, persistence, physical gestures and bounded RT remain deferred; hardware-unverified.

## T014 bounded scheduling coverage (independently accepted)

`tests/core/bounded_test.cpp` adds 18 host tests under protected P016: zero/exact/one-below event, retained sounding and distinct due-tick bounds; oversized entry rejection even on empty windows; release-before-On slot reuse and finite overlap; silent failed conditions counting work; incremental cap failures after staged events/draws; ticket/overflow precedence; huge idle sustain/empty spans and MAX horizons; owned output lifetime; bounded/unbounded split equivalence; explicit prefix/larger-cap retries; and P015 publication/history integration. This is CORE-016 host coverage and bounded integration of existing CORE-004/007/008/009/015 behavior, not expanded official parity or device coverage.

`tests/core/bounded_play.cpp` adds actual self-checking **CoreBoundedPlay** with a shell recording sink deriving remaining capacity, blocked windows with no append/adoption, explicit prefix selection, drain/refill and retry, and exact six-event trace/final-state assertions. All 87 previous tests and both prior demos remain unchanged. Worker GCC14 Debug 64/32-bit builds each passed **105 tests / 6201 checks** and all THREE demos (**4/4 CTest entries**); separate trusted fresh two-ABI gates corroborated these results at `b578b687d991c99ac4c3bbbc47713663ba7d8897`; independent read-only review accepted without findings and the parent verified/integrated that exact commit. Exact revision/commands, precedence, invariants and limits: [T014 ledger](core-t014.md). Stop/publication remain unbounded owned commands; no failing-sink transaction, allocation-free RT, measured coverage percentage or hardware claim. Hardware-unverified.

## T016 selected allocation-failure and sanitizer evidence (independently accepted)

[The accepted ledger](core-t016.md) records the isolated pinned-CppUTest `tests/core/allocation_observer.{hpp,cpp}` / `allocation_test.cpp` corpus. All 18 required owning operations observe positive allocations; each of 147 measured ordinals per configuration actually throws `bad_alloc`, preserves complete caller state, balances failed intermediates and permits immediate same-input control-equivalent retry. M+1 sentinels succeed with exact output/effect comparisons. Ordinary fresh 64/32-bit and sanitized native 64-bit runs each retain CoreTests **119 / 6895**, add isolated **2 / 1530**, and pass all four unchanged demos. Trusted normal **6/6 CTest entries** and all six direct sanitized binaries pass at exact candidate `86812aed35192efe14be1b5f404770fce1828413`; enabled ASan/UBSan/LSan is independently established through actual clean/UAF/overflow/leak controls. Read-only review accepted without findings; parent integrated the exact commit. No production defect reproduced or core/test/demo source weakened. Replacement-new balance is blocks, not arbitrary malloc/pools/bytes; the malloc-backed override limits allocation-family mismatch detection. 441 corpus failures across three configurations are not exhaustive input/branch/concurrency/OS-exhaustion coverage. Hardware, 32-bit sanitizers, alternate compilers and RT remain unverified.

## T015 prepared playback coverage (independently accepted)

`tests/core/handoff_test.cpp` adds 14 host tests under readonly P017. CORE-017 covers privately delegated bounded preparation, complete identity/authored/runtime adoption guards, owned immutable copy/rvalue/lifetime behavior, staged-draw cap/ticket/overflow failures, empty repetition/nonempty staleness, same-cursor P015 invalidation and semantic ABA. Every split 0..33 compares exact trace, complete state/history and consumption against actual bounded/unbounded scheduling, integrating existing CORE-007/008/015/016 behavior without claiming new musical parity.

`tests/core/handoff_play.cpp` adds actual self-checking **CoreHandoffPlay**: scripted probabilistic preparation, checked materialization before offer, deliberate full-sink-preserving refusal, same-plan retry, nonthrowing ownership swap and ticket advancement, stale replay rejection, later window and separately prearranged unbounded stop. It asserts six exact identity/pitch/velocity events and complete final state. All 105 prior tests and three demo sources remain unchanged. Fresh worker GCC14 Debug 64/32-bit builds and final retests each passed **119 tests / 6895 checks**, all FOUR demos (**5/5 CTest entries**), exit 0. Exact base revision, commands, development failures, invariants and limits: [T015 ledger](core-t015.md). Separate trusted fresh two-ABI gates corroborated these results at `a9efa3b5b7c4f43de452764b33bc2f3052ca5a2e`; read-only review accepted without findings, and the parent checked/integrated that exact commit. No generic sink transaction, concurrent/one-shot ownership, allocation-free RT or hardware claim. Hardware-unverified.

## Test case record

Each implemented case should contain:

- Stable ID and selected scope profile (`official-core-4x`).
- Source version, section and PDF/printed page, or explicit inference label.
- Initial composition, editor, transport and media state.
- Actions/virtual time advances, fixed RNG stream if relevant.
- Expected musical state, semantic UI response and/or event trace.
- Unspecified/ambiguous details with chosen policy and rationale.
- Test executable/path, result, environment and exact revision.

Do not copy the guidebook wholesale into fixtures. Describe cases independently. A manual scenario is not executable coverage until a test exists and runs.

## Properties and metamorphic checks

- Edit + undo restores semantic composition; redo restores edited state.
- Rotating by one complete loop restores event positions (subject to a defined automation policy).
- Splitting a render/schedule interval into adjacent windows produces the same event trace as one window; use `[begin, end)` consistently.
- Serialization/import preserves selected musical semantics, not pointer addresses or irrelevant editor state.
- Same-onset exclusive probability groups emit one event for every supplied random decision.
- Changing current zoom does not mutate an already captured cross-screen interval.
- Domain boundary validation rejects invalid IDs/channels/durations without partial mutation.
- Full-loop articulation stays active across successive windows until a defined release/stop condition.

Use seeded/scripted RNG; avoid tests that occasionally fail based on probability. Correlation properties are stronger than checking an approximate average distribution.

## Baseline policy

Keep separate result groups: legacy regression, official behavioral intent, replacement-core tests, integration and physical hardware. A characterization of a legacy bug is not a normative spec. If official intent and current behavior disagree, record a fork decision and test the chosen result.

Historical Windows host evidence: six spec drivers passed; full unit build blocked locally by GCC 13 `<print>` support. The [T001 legacy baseline ledger](baseline-t001.md) now records all nine existing Linux host CTest entries passing with GCC/libstdc++ 14, including UnitTests and the two 32-bit memory/pointer targets. ARM numerical tests remain not-run; debug/release firmware configuration was blocked by the missing DBT v22 toolchain, with compilation not-run. Representative official input fixtures and hardware evidence remain separate future work. Coverage numbers must state which targets were instrumented; T001 did not instrument coverage or implement this scenario register.

## Hardware uncertainty without supervision

The agent should complete host work and report `hardware-unverified`, not block on requests for button presses. Avoid automated device flashing. Once a meaningful software milestone exists, an optional batched bench session can confirm clock jitter, underruns, dense streaming, recording, both displays and power/storage failure behavior. Host tests cannot certify these properties.
