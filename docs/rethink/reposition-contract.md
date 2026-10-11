# P019 — explicit head-only transport reposition

Normative reversible host fork policy for T017. Preserve P015/P016/P017/P018; retain all 119 existing core tests, the two allocation tests/18-fixture corpus and FOUR demo sources unchanged. Add coverage rather than migrate/weaken old tests. No new framework, global clock/RNG, legacy ModelStack, callbacks, shared ownership or production allocator.

## Sources and deliberate limits

Official classic 4.0 guidebook PDF 41 / printed 35, section 3.2, explicitly supports playback from the current grid/zoom start instead of sequence start. PDF 165 / printed 159 supports arranger playback from the current scroll position; PDF 171 / printed 165 discusses changed playback start position. These establish nonzero transport destinations, not this host handoff/reset/chase algorithm. Manual provenance/digests remain in sources.md; selective text inspection does not verify physical gestures/diagrams.

Historical reference `02b83d51e693604458c4e49f7f2468117d43380e`, `src/Clip.cpp` lines 313–335, computes repeatCount = nonnegative newPos / loopLength and normalizes phase by remainder. `src/InstrumentClip.cpp` lines 361–403 similarly handles independent-row positions; independent rows/reverse/pingpong/negative pre-roll remain out of scope. `src/NoteRow.cpp` lines 2407–2428 shows resumePlayback can attempt a late note start when resuming inside an existing gate. Consequently **head-only reposition is not historical full seek/resume parity**: T017 deliberately does not chase already-started finite tails or immediately resume a drone when its head is before the destination phase. Chasing, sample/automation position, arranger/session launch quantization and UI are separately scoped. Local historical excerpts are `.agent-runs/bootstrap/original-{Clip,InstrumentClip,NoteRow}.cpp`; exact official-release equivalence is still unverified.

P004 release-on-seek and P008 history reset remain. P019 concretizes/refines P009's explicitly supplied seek indices for this single-loop slice: the caller supplies an unwrapped musical destination, whose quotient is the explicit zero-based loop iteration. No index is discovered from display/wall time; destination zero supplies iteration zero. This is explicit fork policy and must not be described as exact official semantics.

## Separate clocks, one scalar musical anchor

Add a distinct checked `MusicalPosition` (provisional name), uint64 [0, UINT64_MAX], using existing integer-boundary conventions. It is not implicitly interchangeable with AbsoluteTick. This is nonnegative unwrapped musical tick position in this clip's forward timeline, not a phase-only modulo value or wall/event timestamp.

Extend complete owned PlaybackState with a musical position at its physical `origin`, default zero for every existing activation/restart. Prefer one checked scalar at the end of the inspection aggregate so old legal aggregate fixtures/default semantics survive; no unrelated timeline framework. Physical origin/cursor/event identity/onset/release/history ticks remain AbsoluteTick. At physical t >= origin, musical position is checked `musicalOrigin + (t - origin)`. Phase = musical position % loopLength; iteration = musical position / loopLength. This allows destination 12 at physical tick 0 without negative origin or invented elapsed time.

Normal activation and restart still start musical zero. Normal looping advances the mapped position without rebasing the anchor or resetting history. P015 publication preserves both anchors and complete phase/history/voice promises. P017 full runtime equality must include the new scalar; same physical state/phase with different musical cycles must reject stale prepared adoption.

## Functional reposition, owned release proposal

Add a small operation provisionally `repositionClip(current, at, destination, newActivation)` returning an owned replacement player plus releases or distinct typed RepositionError. Inputs stay unchanged on success, typed failure and allocation exceptions. No unchecked runtime constructor or test-only private mutation. The shell materializes/accepts releases before nonthrowing ownership adoption; this result is not an arbitrary sink transaction or globally one-shot plan.

Validation precedence: **InvalidCursor -> ActivationNotIncreasing -> TimeOverflow**. `at` must equal current physical cursor; newActivation must be strictly greater than current activation (global sink uniqueness stays shell-owned). Active and stopped players are accepted; stopped player emits no old releases. Even an equal musical destination is an explicit fresh activation, not a no-op.

Release every retained sounding event exactly once at `at` with OLD complete identity/pitch/velocity, in existing deterministic Off order; include an old finite voice due at cursor, no duplicates. Replacement owns unchanged authored Clip, active=true, activation=newActivation, physical origin=cursor=at, musical anchor=destination, empty sounding/history. No ticket input/consumption and no On emitted by reposition itself. All new On events wait for the next actual nonempty schedule, including a head exactly at the destination.

For a note head n and anchor phase p, first offset is `n-p` if n>=p, otherwise `loopLength-(p-n)`, computed without overflow. Check initial physical origin+offset; overflow rejects the whole proposal before returning releases. If the corresponding musical position cannot be represented, that head is exhausted/null (not wrapping to zero). Otherwise store the aligned physical head. No skipped-loop traversal, chasing earlier tails, or sustaining old ownership across the activation. A passed sustained head starts once; failed conditions retry at future aligned heads; all existing probability/group rules remain.

## Scheduling/publication integration and checked horizons

Use the actual existing scheduler/evaluator, not an alternate seek scheduler. Iteration uses mapped musical position at each due physical tick, never just (due-origin)/length after a reposition. All existing zero-anchor behavior, event ordering, cap checks and explicit ticket rules survive.

After existing entry validation (invalid window, stopped, all ticket values, oversized bounded sounding, valid empty success), reject a NONEMPTY window with unrepresentable mapped **end** as PlaybackError::TimeOverflow before staging/draws. Empty windows remain successful. This is a separate musical uint64 horizon, not a loop-counter wrap or reason to advance a partial prefix silently. Due positions are representable within a valid half-open window. Accepted finite heads require both physical and musical release position arithmetic to fit; overflow is the existing atomic TimeOverflow before On growth/caps. Subsequent heads become null if either clock horizon is exceeded. Zero-anchor behavior is unchanged because physical arithmetic already implies musical representability there. Explicit stop/reposition can release voices at a horizon cursor; no event beyond a representable nonempty half-open window is fabricated.

P015 rebuilding uses the SAME musical mapping for newly authored heads, preserving musical anchor/iteration. Preserve its validation precedence and initial-anchor physical alignment-overflow check, even before sustained suppression: for anchor phase p use the first offset above, replacing the old zero-phase offset n. Then align future heads at/after cursor without per-loop scanning, and preserve exhausted logical/physical horizons. Retained finite promised deadlines/velocities and sustained suppression remain unchanged. No retroactive On or draws. Plain restart after seeking resets musical zero and retains its existing release/new-ID semantics.

## Required independent tests/demo/fault validation

Add focused CppUTest tests in new sources, preserving old sources:

- Checked destination boundaries/types, nonzero phase at physical zero, active/stopped/repeated cursor reposition, zero/default restart; complete input immutability and owned lifetime.
- Exact old-voice releases (overlaps/sustains/cursor-due), no immediate new On or gate chasing, future heads and conditions/iteration at selected phase and later wraps.
- Full guard precedence; initial physical overflow; logical MAX/near-MAX end/release/head horizons, valid empty windows and retry; no overflow/wrap/partial draw results.
- Bounded/unbounded/partition equivalence with scripted probabilities after reposition, typed cap/ticket failures preserving complete mapped state and explicit retry.
- Publication/undo at nonzero musical anchor correctly aligns heads, preserves mapped iteration/history/promises/horizons; restart resets zero.
- Prepared bounded playback/adoption after seeking; stale plans reject same-cursor reposition and same physical/phase state with different musical iteration anchors. Full new-field equality must guard even empty plans.

Add real **CoreRepositionPlay** executable/CTest entry. Exercise old probabilistic playback, reposition at the current physical cursor to a nonzero musical cycle/phase, old ownership release, actual iteration onset at destination, later aligned finite/drone heads, bounded preparation/adoption, ticket advancement only on accepted output and explicit stop. Use an actual fixed-slot atomic nonthrowing shell sink, do all allocation/materialization before offer, deliberately refuse the reposition releases and prove complete player/sink/script unchanged before accepting the same proposal and adopting nonthrowingly. Assert a declared exact identity/pitch/velocity trace and complete running/stopped snapshot/runtime/history/musical anchor. Do not fake a generic sink rollback or device timing proof. Earlier four demos remain independent.

Add a separate test source to existing CoreAllocationTests (do not alter old observer/test sources), with required `ALLOCATION_SWEEP` label **reposition** in addition to unchanged 18 labels. Reuse actual observer: meaningful nonzero-anchor before-state with sounding/history/pending values, successful M>0 control, every observed ordinal bad_alloc/input preservation/no result/live balance, immediate same-input retry, M+1 full control-equivalent sentinel. Report actual counts, not a pinned number. Extend trusted validation through explicit extra target/operation parameters while retaining T016 defaults.

Trusted `core-reposition` profile requires all SEVEN CTest entries in fresh GCC14 Debug 64/32-bit builds and direct native ASan/UBSan/LSan runs of all seven binaries, with actual controls, flags/runtimes and all 19 selected operation reports. All existing tests/demos/fault corpus remain. Ledger `docs/rethink/core-t017.md`: exact commands/base/results, development failures, policy/source distinctions and worker vs trusted/review/integrated evidence.

This is allocating head-only host reposition, not full historical seek/chase, row loops/mutes, reverse/pingpong, tempo/automation/media seeking, UI/device/sink concurrency, allocation-free RT, exhaustive failure paths or hardware timing. No publishing/flashing.
