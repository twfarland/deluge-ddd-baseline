# T015 — prepared bounded playback and checked shell adoption

Status: **independently accepted and integrated** at exact candidate `a9efa3b5b7c4f43de452764b33bc2f3052ca5a2e`, task run `20261011T014926Z-dc331f85`, bounded batch `20261011T014926Z-d5b0c8da`. Trusted fresh GCC14 Debug 64/32-bit gates each passed **119 tests / 6895 checks and all FOUR demos (5/5 CTest entries)**; separate read-only review accepted without findings. Worker evidence below remains separate: base `8a4c686e0b3a602c94dc093bcfae8ac08e0c17fc` plus then-uncommitted T015 changes. The worker did not commit, publish or flash; the supervisor created and fast-forwarded the exact validated candidate. Only `src/core/`, `tests/core/`, `docs/rethink/` changed. All 105 prior tests, three prior demo sources, P015/P016/P017 contracts, queue, scripts and protected files remain unchanged.

Read the complete readonly `.agent-context/handoff-policy.md` P017, task context, AGENTS.md, README/scope/architecture/behavior, relevant task acceptance, current performance implementation and bounded fixtures/tests, and P015/P016 contracts selectively. This is **reversible host fork policy**, not newly asserted official source provenance. Original probability/drone intent remains the existing manual-linked CORE-007/008 and CORE-004 (official guidebooks PDF 70 / printed 64 and PDF 54 / printed 48). Preparation/adoption is CORE-017 under P017, not an official live-device transaction claim.

## A016 — functional preparation, guarded proposal, exclusive shell adoption

`src/core/handoff.hpp` / `handoff.cpp` add:

- `prepareBoundedPlayback(current, begin, end, tickets, limits)` returning `expected<PreparedPlayback, PlaybackError>`.
- `adoptPreparedPlayback(current, prepared)` returning `expected<ClipPlayer, AdoptionError>`.

Preparation copies the player into private ownership and calls the **actual `ClipPlayer::scheduleBounded`**. There is no duplicate scheduler, cap engine, condition evaluator or framework. All P016 validation/error ordering, event/sounding/due-tick caps, half-open windows, horizon handling, actual events and actual `ticketsConsumed` are preserved. No unbounded scheduling then retrospective cap test. Typed failure exposes no plan, events or partial consumption. No caller script offset exists in core.

`PreparedPlayback` owns the complete before Clip and PlaybackState, replacement player, and actual ScheduledBatch. All four records are private const members; construction is private and only successful preparation can construct it. There is no public replacement getter/factory, mutable evidence, borrowed reference/span, hash/fingerprint, version counter, callback, global discovery or shared ownership. Clip stays nonassignable. `beforeSnapshot()`, `beforeState()` and `batch()` return independently owned inspection values; `ticketsConsumed()` is a scalar.

The explicitly defaulted copy constructor suppresses implicit destructive move construction. Rvalues **copy**, including through `std::expected` moves. Copy/move assignment are unavailable. Source and destination stay coherent and independently adoptable against equal current values; this is deliberately not a no-throw or allocation-free plan. Copies, returned inspection, expected values and replacement materialization can allocate. The tests assert these type contracts, copy/rvalue both sides, inspection mutation isolation, and lifetime beyond caller/plan/proposal destruction.

Preparation never writes through current, tickets or authored input. Scheduling mutates only the private replacement. Failure during scheduler staging, before-evidence copying, plan copying or expected-result construction destroys local ownership and cannot modify inputs. Adoption likewise only inspects/copies const input. This is a structural exception guarantee, **not allocation-fault-injection evidence**: fault injection was not run and ordinary allocation exceptions remain exceptions, not PlaybackError.

### Complete guards and precedence

Adoption checks:

1. Current snapshot ClipId versus prepared before ClipId: `WrongClip`.
2. Complete semantic authored equality: `StaleSnapshot` (loop length and every owned note value, including identity, onset, pitch, velocity, articulation and condition).
3. Complete `PlaybackState::operator==`: `StaleRuntime` (activation, origin, cursor, active, every pending head, every sounding identity/pitch/velocity/promised release, and all history entries/ticks/outcomes).

Only after these checks is the owned replacement copied out. Inspection/check copying can throw with unchanged inputs. Success and failure mutate neither player nor plan. Legal activation, scheduling, stop and P015 publication build test discrepancies; no arbitrary runtime constructors, private mutation or test-only access were added.

This is a **checked proposal, not a core commit**. A nonempty advancing plan is stale against its adopted state; empty no-op plans may repeatedly validate and consume/emit nothing. Equal complete restored values deliberately validate (semantic ABA), including publication remove/restore where no runtime promise was lost. Snapshot restoration after losing sustain ownership does not restore complete runtime and is rejected. Same-snapshot publication draining a release at the cursor also invalidates a runtime plan. No one-shot token, concurrent ownership protection or exactly-once service is claimed.

## Focused executable coverage

`tests/core/handoff_test.cpp` adds **14 tests** to pinned CppUTest, for 119 total:

- Success preserves current/snapshot/script; exact actual output and consumption; owned immutable inspection.
- Plan lifetime after all inputs die, copy/rvalue coherence with both sides still usable, independently owned checked proposals, batch lifetime after plan/proposal destruction.
- Event, sounding and due-tick failures after staged events/draws; staged-draw ticket shortage and overflow; invalid suffix tickets, invalid window, stopped and oversized empty entry. Errors are compared directly with the existing bounded engine and complete current values stay unchanged.
- Empty repeat, nonempty stale replay; identity/snapshot/runtime precedence; changed loop; activation, origin, cursor, active and pending changes via legal operations.
- Same-cursor P015 authored invalidation, semantic authored/runtime ABA restoration, natural-release drain with unchanged snapshot, isolated silent history discrepancy, retained velocity/deadline discrepancy, sounding onset identity discrepancy at equal cursor/pending/history/deadline, and restored-snapshot sustain pending/ownership discrepancy.
- Every two-window split **0..33** with fresh/latched conditions, conditional sustain, iteration and overlapping finite ownership: actual batches compared to direct bounded scheduling, and combined exact trace/full final state/history/ticket count compared to unbounded scheduling.

No prior source test or demo was changed, ignored or removed. No new framework. CppUTest pin remains `eccbc2190c672e598c1dd2bf5e4295f5ba27aad1` (verified in the fetched checkout).

### CoreHandoffPlay

`tests/core/handoff_play.cpp` is a real self-checking executable and CTest entry. One shell owns player, scripted tickets/offset and a fixed six-slot recording sink. The sink preflights available allowance and physical slots **before writes**; all slot assignments are statically checked nonthrowing; it performs no device effect/callback. Thus this particular single-threaded sink offers all-or-none nonthrowing acceptance. Full sink equality checks include slots, occupancy and allowance, not just output count.

1. Prepare actual fresh-50% finite scheduling plus an Always drone for `[0,8)`: ticket 0 accepts the finite event; the batch contains three events. Complete current values remain unchanged.
2. Validate and materialize checked replacement ownership and batch before output. Two available slots deliberately refuse the valid three-event batch. Assert full sink, player state/ownership and script offset unchanged.
3. Correct availability and retry **the same plan**. Validate/materialize again before offer; accept all three events, adopt by statically nonthrowing `unique_ptr::swap`, and advance offset once. Old-plan adoption against the advanced state rejects `StaleRuntime`.
4. Continue `[8,17)` using tickets 19 (fail at 8) then 0 (pass at 16); offer/adopt separately. Assert full runtime equals direct scheduling, exact phase/pending heads/snapshot and full history (`p50=true` at tick 16, all other entries empty).
5. Prearrange two slots for a separately owned stop proposal, accept its releases, then swap ownership. Stop remains **unbounded**, not certified by scheduling caps.

Declared full trace (all velocity 90, activation 1): On note 1/pitch 60 at 0, On note 2/pitch 72 at 0, Off note 1/onset 0 at 1, On note 1/pitch 60 at 16, Off note 1/onset 16 at 17, Off note 2/onset 0 at 17. Final cursor 17/origin 0/activation 1, inactive, no sounding/pending/history, unchanged snapshot, exactly three tickets consumed. Full identity/pitch/velocity event values and complete stopped state are asserted; mismatch returns nonzero. Old owners are never continued against the sink.

## Actual worker commands and results

Environment: Linux `6.18.33.2-microsoft-standard-WSL2`, x86_64, Ubuntu GCC/G++ **14.2.0** (`14.2.0-4ubuntu2~24.04.1`), libstdc++ C++23, CMake **3.28.3**, Ninja **1.11.1**. Revision is the base above plus uncommitted implementation. Fresh final build directories below did not exist before configuration. Commands ran with literal bits **64** and **32**, in parallel independent build directories:

```sh
cmake -S tests/core -B /tmp/t015-final-${bits} -G Ninja \
  -DCMAKE_C_COMPILER=gcc-14 -DCMAKE_CXX_COMPILER=g++-14 \
  -DCMAKE_BUILD_TYPE=Debug -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
  -DCMAKE_C_FLAGS=-m${bits} -DCMAKE_CXX_FLAGS=-m${bits} \
  > /tmp/t015-final-config${bits}.log 2>&1
cmake --build /tmp/t015-final-${bits} -j 2 > /tmp/t015-final-build${bits}.log 2>&1
ctest --test-dir /tmp/t015-final-${bits} --no-tests=error --verbose \
  > /tmp/t015-final-test${bits}.log 2>&1
```

Fresh configure/build/CTest: **exit 0 each**, both ABIs; **119 tests / 6895 checks**, 0 ignored/filtered, plus all FOUR demos, **5/5 CTest entries** each. After strengthening the demo's refusal assertion to compare complete sink state, final rebuild/retest also passed:

```sh
cmake --build /tmp/t015-final-${bits} -j 2 > /tmp/t015-final-rebuild${bits}.log 2>&1
ctest --test-dir /tmp/t015-final-${bits} --no-tests=error --verbose \
  > /tmp/t015-final-retest${bits}.log 2>&1
readelf -h /tmp/t015-final-64/CoreTests | grep Class
readelf -h /tmp/t015-final-32/CoreTests | grep Class
```

Final rebuild/CTest **exit 0 each**, identical counts and all five entries in each ABI. `readelf` reports ELF64 / ELF32 respectively (exit 0); the same `readelf -h ... | grep Class` check on each CoreHandoffPlay also reports the corresponding ABI. `git diff --check` exited 0 after documentation updates. A `git diff --name-only --` check explicitly listing protected files, previous performance/test/demo sources and P015/P016/P017 contracts returned no paths. CoreTests, CoreEditPlay, CoreLiveEditPlay, CoreBoundedPlay and CoreHandoffPlay are all covered. These are worker observations, **not trusted supervisor acceptance**. Planning/harness gates were left to the supervisor.

### Development failures, not hidden passes

Initial `/tmp/t015-core-64` configuration exited 0, first build exited 1 on mixed const/nonconst pointer `std::array` deduction in the new lifetime test; changed to explicit const-pointer array. Retry build exited 0; CTest exited 8 because demo wrongly assumed fresh plus cold latched percentage shared one draw. A fresh/fresh alternative then also failed demo refusal (both ABIs, CTest exit 8): two fresh 50% members correctly form an exclusive group, so output was smaller than assumed. CoreTests at that stage passed 119/6895 and the prior demos passed; these runs were **not** all-target passes. Corrected demo to fresh finite plus Always drone without changing any scheduler/condition policy or weakening final assertions. The fresh final runs above then passed. An ancillary `file` inspection was unavailable (command not found); ELF ABI verification used `readelf` instead.

## Trusted execution, independent review and integration

The supervisor independently ran mounted `/trusted/gates.py core-handoff --root /workspace` at exact candidate `a9efa3b5b7c4f43de452764b33bc2f3052ca5a2e`, exit 0. Boundary/include/actual compile-source checks, immutable CppUTest pin, fresh 64/32-bit C++23 probes and all five actual CTest registrations passed. Each fresh ABI configure/build/verbose CTest exited 0: **119 tests / 6895 checks**, 0 ignored/filtered, and CoreEditPlay/CoreLiveEditPlay/CoreBoundedPlay/CoreHandoffPlay, **5/5 entries**. Logs: `.agent-runs/20261011T014926Z-dc331f85/attempt-0/gates/{stdout,stderr}.log`.

Read-only review inspected protected P017, task/diff/evidence/gates, actual implementation/tests and relevant ownership/scheduling sources. It accepted without findings, including copy-only rvalue coherence, complete staleness/ABA guards, private bounded delegation, and actual allocation-before-offer/nonthrowing-adoption protocol in the particular demo sink. It did not execute tests; allocation-exception atomicity was assessed structurally, not fault-injected. Receipt: the same run's `attempt-0/review.json`.

The parent checked clean exact HEAD and original base, then fast-forwarded `rethink/core-first`; no rebase/merge or inferred acceptance. The one-task batch stopped at its task limit after **1201.031 seconds**, no active child, complete observed usage: **34 requests / 1,164,483 tokens / reported cost $0.499526**. No supervisor repair was needed; the worker development failures above remain explicit. Reported pricing is not a hard billing guarantee. Normal container absence/scoped credential deletion and released JSON lease are separately verified; crash/overnight/device durability is not implied.

Protected-profile preparation passed **94 Python tests on Windows/Linux**, including held-out omission rejection for every required CTest target. Planning: 15 tasks / 17 scenario specifications, not executable coverage. No legacy/firmware/device run is inferred from this host milestone.

## Limits

Host copying/planning/materialization allocates. P016 bounds emitted events, sounding growth and processed due groups only, not authored data size, total CPU, memory, allocations, wall-time or device timing. No new total RT guarantee. Stop/publication/restart remain separately scoped unbounded operations.

The shell must exclusively own sink/player/offset from validation through adoption; this is not a lock against concurrent changes. No arbitrary failing-sink transaction: a device that partially emits or throws after partial effects cannot be rolled back by this protocol; ambiguous acceptance must not trigger automatic replay. No global replay/one-shot ownership, publication release handoff, concurrent adoption, seek/mute/rows, persistence, audio/device wiring or historical firmware-equivalence claim.

Sanitizers, allocation fault injection, instrumented coverage, firmware build, audible/device testing and physical hardware: **not-run / hardware-unverified**. Exception preservation is structurally supported, not fault-injection-certified. Supervisor independently owns exact-candidate gates, review and integration.
