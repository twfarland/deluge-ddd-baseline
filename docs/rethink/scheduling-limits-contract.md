# P016 — bounded forward scheduling and backpressure

Normative reversible fork policy for T014, not official historical behavior or device-readiness proof. Extend the existing half-open transactional ClipPlayer scheduler; preserve P007/P008/P009 conditions, P015 publication and all earlier unlimited host behavior/tests.

## Explicit limits

Add a small bounded scheduling API taking caller-owned limits for:

- Maximum total emitted events in this call (Off and On both count).
- Maximum sounding ownership after each due-tick group and on success.
- Maximum processed distinct due absolute ticks in this call, including condition-failed/no-output groups and release-only groups.

Use a simple value type with nonnegative counts; zero is valid, not a magic unlimited sentinel. Size/count conversion must not silently wrap. A supplied limit means a real finite bound. Keep existing schedule overloads as explicitly unbounded host conveniences for compatibility; bounded scheduling must not implement an unlimited run and reject only after constructing the whole batch.

Limits apply to scheduling only in this slice. Stop/restart/publication remain existing owned transactional commands, not silently certified bounded. A future device adapter must reserve release/adoption capacity explicitly; never drop an Off or claim that limits here transact with an external sink.

## Atomic enforcement

Return distinguishable typed failures for event, sounding and due-tick/work exhaustion. Errors expose no batch, no partial ticketsConsumed and leave player state (cursor, history, ownership and pending heads) unchanged. Input tickets are immutable; callers advance their script offset only after success. Allocation exceptions remain ordinary exceptions with unchanged runtime, not real-time-safe typed results.

Validate window/cursor, active state and all supplied tickets using existing precedence before bounded processing. Reject an already oversized sounding state before staging, even for an empty window. Empty valid windows otherwise succeed with no event/work consumption. Document limit-error precedence where multiple bounds are exhausted.

Check event capacity before growing the output vector and work capacity before processing another due tick. Check sounding capacity after the group's releases and before adding accepted new ownership, so a same-tick Off frees a slot for an On. Never momentarily grow beyond the bound. Existing release-before-onset order and deterministic pitched-lane/identity ordering remain.

Conditional failures still consume a due-tick budget: otherwise a silent probabilistic/iteration pattern could traverse arbitrarily many loops under a zero-event limit. A sustain that already sounds or an empty clip can advance over enormous idle spans without artificial loop/tick traversal, subject to the existing sounding bound.

Insufficient/invalid tickets and time overflow retain their existing atomic semantics. Horizon and UINT64_MAX behavior do not change. A failed larger window may be retried with an explicitly smaller contiguous prefix from the same cursor, or larger limits; no implicit truncation, resumable partial batch, skipped heads, rebasing or discarded releases.

## Backpressure and equivalence

The shell supplies remaining recording/output slots as the event cap and prearranges capacity before applying a successful owned batch. No sink callback/clock/device discovery in core. Returned batches may outlive the player. Core success does not guarantee that a subsequently failing sink committed; application adoption/recording is separate.

With limits large enough not to exhaust, bounded and existing unbounded scheduling must produce identical trace, consumption and final state. Splitting at caller-selected boundaries and retrying failed windows with smaller successful prefixes must preserve combined traces/history/ownership when the same ticket script and publication sequence are used. Caps are per call; sounding is a retained-state bound, not a reset-per-window allowance. No limit is silently raised by retries or convenience wrappers.

## Required executable evidence

Retain all 87 existing tests and both self-checking demos unchanged. Use existing pinned CppUTest, no third framework. Add tests for each bound at zero/exact/one-below, already oversized state, simultaneous Off/On slot reuse, overlapping finite ownership, deterministic error atomicity after earlier staged events/draws, ticket errors/overflow, silent failed conditions exhausting work, huge empty/sustained idle spans, equivalence to unbounded scheduling, smaller-prefix/larger-cap retry, publication/condition integration and owned output lifetime.

Add **CoreBoundedPlay**, an actual self-checking executable/CTest entry with a shell recording sink: derive available slots, demonstrate a blocked window with no append/adoption, explicitly retry a successful prefix, drain/refill caller capacity, and assert a full trace/final state. Do not print a canned trace or claim a general failing-sink transaction. Existing CoreEditPlay/CoreLiveEditPlay remain independent regressions.

Result ledger: `docs/rethink/core-t014.md`, including policy/error precedence, exact commands/revisions/results and worker versus trusted/review evidence. Fresh GCC14 Debug 64/32-bit gates must register/pass CoreTests and all three demos (4 CTest entries).

This bounds due-group processing, emitted event count and sounding growth, not total CPU instructions, authored note count, snapshot copying, heap allocation, wall-time, ISR/DMA/cache behavior or audible hardware. Sanitizer/fault-injection/coverage/device results must be labeled not-run unless actually established.
