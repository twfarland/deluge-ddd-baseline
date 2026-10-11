# P015 — cursor-boundary authored snapshot publication

Normative reversible fork policy for T013, not a claim of exact official/historical live-edit behavior. Builds on accepted P004 release ownership, P007/P008 condition history and P009 iteration/activation, and T003–T007 immutable composition/edit/performance values. Device publication, sample CUT/stretch, persistence, seek, mute and independent row loops remain separate.

## Boundary and ownership

Introduce a small functional performance operation, provisionally `publishClip(player, expectedBefore, after, at)`. It returns an owned replacement player plus an owned release-event batch, or a typed failure. The input player and both Clips remain unchanged on success, failure and allocation exceptions. No global discovery, clock/RNG/input/sink callbacks, event bus or legacy dependency.

Prefer returning a replacement value to making immutable Clip assignable or adding shared ownership to the core. The exact names can be simple, but the API must expose no borrowed output lifetimes. Owned authored-snapshot inspection is acceptable. The shell adopts the replacement and applies its batch once; it must not continue both old and new players against the same sink. Existing ActivationId uniqueness responsibilities remain. Atomicity is inside core, not a transaction with an external sink or a multi-threaded hardware swap.

Only an active instance, at its exact committed cursor, is supported. Invalid cursor must reject even while stopped. Expected/current/after ClipIds must agree; expectedBefore must equal the complete current authored snapshot, using the same semantic-value/ABA policy as T004. After must have the same loop length. Wrong clip, stale snapshot, stopped instance, loop resize and arithmetic overflow reject without any publication/output. Document remaining validation precedence. Loop resizing is deliberately unsupported, not silently restart/seek.

Preserve ActivationId, origin, cursor, repeat phase and ConditionHistory. Publication consumes no random tickets and evaluates no conditions. There is no new activation or history reset. Snapshot changes affect subsequent onsets, not a retroactive scan of the preceding loop.

## Sounding reconciliation

Match sounding ownership by NoteId, not index, pitch alone or pointers. For each sounding event:

- Release once at `at` if its note was removed, its pitch changed, or articulation **kind** changed (finite versus sustained).
- Also release any finite event whose already promised natural release is exactly `at`. This drains boundary releases into the publication batch, prevents duplicates in the next schedule, and permits canonical release ordering within that batch.
- Otherwise preserve exact identity, onset, pitch, original velocity and promised release. This includes every overlapping finite instance of the same NoteId.
- Changing finite duration preserves currently sounding instances' old deadlines; future instances use the new duration. Changing velocity, condition or finite onset changes future behavior without rewriting an already sounding voice. This is explicit fork policy, not inferred exact 4.x parity.
- A retained sounding sustained note stays suppressed from future onsets, including after velocity/condition changes. It neither reevaluates conditions nor retriggers. Removal/pitch/kind changes release it; a replacement may first sound at its next eligible authored onset.

Return Off events in existing pitched-lane / NoteId / original-onset order, using old sounding values for exact pairing. Publication emits no On events. The following nonempty half-open schedule may emit onsets at `at`, after publication's releases. Repeated publications at the same cursor follow shell command order; no global sorting across separate commands is promised.

Even an identical snapshot publication may drain a finite natural release due exactly at the cursor; it must never release an unaffected voice early or retrigger a sustain. Away from due releases it preserves equivalent runtime state and future traces.

## Pending onsets and horizon

Rebuild pending onsets in the new snapshot's authored order; sorting input notes must not change event selection/order. For each finite note or not-yet-sounding sustain, choose its first occurrence `origin + authoredOnset + k * loopLength` at or after `cursor`. Positions earlier in the current loop wait until the next loop; positions equal to cursor remain pending for the next nonempty schedule. Do not replay missed heads, create a current-tail voice or emit unsolicited audition.

Use checked 64-bit arithmetic, not repeated tick/loop traversal. If initial `origin + authoredOnset` is unrepresentable, reject atomically with TimeOverflow. If that initial occurrence is valid but no further occurrence fits, keep the exhausted horizon as no pending onset, consistent with T005. A representable onset at UINT64_MAX remains pending but cannot be included in a nonempty representable half-open window. Finite off overflow remains the existing schedule-time atomic error, not a fabricated/clamped release.

Keep the new snapshot owned independently of caller lifetimes. Stop releases surviving ownership once; restart uses the newly published snapshot, a fresh supplied activation and existing history reset semantics. Existing forward schedule/condition behavior is retained.

## Required executable evidence

Retain all existing core tests, the exact CoreEditPlay six-event trace, pinned CppUTest and standalone two-ABI builds. Add focused publication tests for:

1. Same-boundary natural/deletion/pitch/kind releases, deterministic order and no duplicate Off.
2. Finite duration, velocity, condition and onset changes; overlapping finite ownership retains old deadlines.
3. Sustained retention, release, newly inserted/replaced conditional sustain and subsequent retry/no-retrigger behavior.
4. Future head alignment before/equal/after cursor, nonzero origins, reordered input and exhausted/overflow horizons without per-loop traversal.
5. Stale/wrong-clip/resize/stopped/wrong-time rejection and immutable input/snapshot lifetime; success also leaves input untouched.
6. History/phase/activation preservation, no publication ticket consumption, subsequent conditional draws with exact scripted consumption.
7. Identical publication-boundary sequences with different schedule window partitions yield identical combined traces and final state; multiple publications/undo at one cursor must not duplicate ownership or releases.
8. Stop/restart after publication uses the right snapshot/identity and no orphan voice.

Add **CoreLiveEditPlay**, an actual self-checking executable and CTest entry using T004 edit/undo or redo, T013 publication, forward scheduling and a shell recording sink. It must assert a declared full trace/final state and return nonzero on mismatch; do not merely print a canned trace. Keep CoreEditPlay unchanged so the earlier milestone remains independent evidence.

The result ledger is `docs/rethink/core-t013.md`, with policy/invariants, actual commands/revisions/results, worker versus trusted/review evidence and explicit limits. Architecture/behavior documentation may mark only the actually implemented portion of CORE-004/CORE-015, not mute/seek/device/RT/full parity.

No bounded-allocation/event-volume, sanitizer/coverage percentage, audible behavior, physical gesture or hardware readiness claim follows from these host tests.
