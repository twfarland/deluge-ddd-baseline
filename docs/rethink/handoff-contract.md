# P017 — prepared bounded playback and checked adoption

Normative reversible host fork policy for T015. Preserve P015 publication and P016 scheduling limits without weakening or changing their existing APIs, tests or demos. This closes a shell handoff gap, not arbitrary sink atomicity, distributed exactly-once delivery or concurrent device ownership.

## Prepare without mutation

Add a small functional operation, provisionally `prepareBoundedPlayback(current, begin, end, tickets, limits)`. Return a valid owned prepared plan or the existing typed PlaybackError. Delegate to the actual P016 bounded scheduler on privately owned state; do not duplicate its timeline/condition/cap engine or bypass bounds. Current player, input tickets and composition stay unchanged on success, typed error and allocation exceptions.

The plan owns complete expected-before authored snapshot and runtime state, the resulting replacement player, and the actual owned ScheduledBatch (events plus ticketsConsumed). No borrowed input/output lifetimes, fingerprints with collision assumptions, globals, callbacks, clock/RNG discovery, shared ownership or framework. Use an immutable plan with private checked construction and no assignable public evidence fields; expose owned inspection/batch values and scalar consumption as useful. Keep Clip nonassignable.

Copying a plan must be independent. Prefer a copy-only immutable plan (no explicitly destructive move constructor: rvalues can copy) so moving cannot leave an apparently adoptable incoherent before/after/batch record. Clearly test/document plan copy/rvalue behavior; do not silently permit an invalid moved-from plan. Host copies/allocations are acceptable and must be disclosed; no no-throw/allocation-free plan promise.

Preparation consumes no external script offset. A failed preparation exposes no partial plan/batch/consumption and changes no player state, even after the underlying scheduler privately stages events/draws. Empty windows preserve existing P016 validation and zero output/consumption semantics.

## Checked proposal, not irreversible commit

Add a functional operation, provisionally `adoptPreparedPlayback(current, prepared)`, returning an owned replacement player or distinct typed WrongClip/StaleSnapshot/StaleRuntime failures. Validate current ClipId and complete authored value, then complete runtime equality (activation, origin, cursor, active flag, all pending heads, sounding identities/values/releases and condition history). Equality uses the existing semantic/ABA policy, not pointer identity or a monotonic version counter. Document precedence.

Neither successful nor failed adoption mutates current or the plan. No unchecked public replacement getter/factory that bypasses the before-state guard. The shell obtains the checked replacement and an owned batch, completes any potentially throwing allocation/construction before offering output, then adopts the replacement and advances ticket offset only when the offered batch is accepted.

A nonempty successfully adopted advance makes the old plan stale for that new current player. Repeated empty/no-op plans may remain semantically valid and emit/consume nothing. Equal restored complete values are deliberately accepted. This is not a global replay/one-shot token, nor a lock against a different thread changing state between validation and shell adoption. The application must own exclusive player/sink/script-offset access; do not continue old/new players against one sink.

## Shell refusal/retry protocol

Core has no sink callback or transaction coordinator. Add **CoreHandoffPlay**, a real self-checking executable/CTest entry using a single-threaded shell-owned fixed/preallocated recording sink with an explicit all-or-none, nonthrowing batch offer. State what makes that particular sink atomic; do not extrapolate to arbitrary adapters.

The demo must prepare actual probabilistic bounded scheduling (scripted tickets), validate/materialize a replacement and batch before offering output, deliberately refuse a valid batch, and prove sink/player/script offset unchanged. Retry the same prepared plan under corrected sink availability, accept the complete batch, then adopt using a nonthrowing shell ownership swap and advance offset exactly once. Show old-plan stale rejection against the adopted nonempty state. Continue at least one later window and stop with separately prearranged capacity, asserting a declared full identity/pitch/velocity trace and final state/history/pending heads/snapshot. The old unbounded stop is not certified bounded.

If a real sink performs partial effects or throws after partial output, this protocol alone cannot roll them back. No automatic replay after ambiguous acceptance. Concurrent adoption, publication release handoff, seek, mute, persistence, audio/device wiring and allocation-free RT remain separately scoped.

## Required tests and gates

Retain all 105 prior tests and three demo sources unchanged; use pinned CppUTest and existing test conventions. Add focused tests for:

- Prepared success/error/exception structure leaves input untouched; outputs own lifetimes after caller destruction.
- Event/sounding/work caps and ticket/overflow errors propagate unchanged, including after staged draws.
- Prepared/adopted scheduling equals direct bounded/unbounded scheduling with exact history/consumption and differing schedule partitions.
- Wrong ClipId, same-ID changed snapshot, runtime activation/origin/cursor/active/sounding/pending/history discrepancies reject with unchanged inputs. Construct discrepancies through legal core operations, not new arbitrary runtime constructors or test-only mutation of private state.
- P015 publication at the same cursor invalidates stale authored/runtime plans as appropriate; equal snapshot/runtime restoration permits semantic ABA.
- Empty plan repeat, nonempty stale replay, plan copies/rvalue handling and immutable inspection values.
- Shell refusal then retry preserves phase/ownership/script consumption and no duplicate event delivery, using the real demo rather than canned output.

Result ledger: `docs/rethink/core-t015.md`, with actual commands/revisions/results, public policy/invariants/precedence, worker versus trusted/review evidence and explicit limits. Fresh GCC14 Debug 64/32-bit gates require CoreTests plus CoreEditPlay/CoreLiveEditPlay/CoreBoundedPlay/CoreHandoffPlay: five CTest entries.

Planning/output is host-owned and allocating; due/event/sounding caps remain P016 bounds, not total CPU, memory, allocation, wall-time or device guarantees. Sanitizers, allocation fault injection, instrumented coverage, firmware and physical hardware are not-run unless actually established.
