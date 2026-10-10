# T005 — deterministic forward virtual-time performance

Status: independently accepted and integrated at `cda605a7b5920679856a2e2bcfd0eb809acb5a1e` in run `20261010T082542Z-225e1d02`. Trusted GCC14 C++23 Debug builds passed 46 tests / 1044 checks and the self-checking CoreEditPlay trace in each 64-bit and 32-bit ABI (2/2 CTest entries each), plus boundary/compile-source checks. Read-only review accepted with one low documentation-precedence finding, corrected below. Worker evidence remains separate from supervisor evidence. Scope `official-core-4x`, base revision `37258db152fd70e1fe73ed5f8ec7d53c3018f803` plus uncommitted T005 files. No commit, publishing or flashing. This is not replacement firmware or device/audio acceptance.

## A011 — owned clip instance, transactional forward windows

`src/core/performance.hpp` / `.cpp` add `ClipPlayer` over accepted T003 Clip/Note values and T004 edit results. The player owns an independent immutable authored Clip copy. No caller clip lifetime is required after activation. Running snapshot publication/reconciliation is **deferred**: an edit creates a separate value and cannot change this player's snapshot. Restart uses the same snapshot; to play another snapshot the shell must deactivate the old player and activate another with a fresh identity. This does not implement active-note preservation across publication.

- Absolute time is a checked unsigned **64-bit** `AbsoluteTick`, distinct from authored 32-bit TickPosition/Duration. Activation origin and committed cursor are explicit. The first onset is origin + authored onset; there is no late-start discovery, global clock, RNG, device, UI or filesystem input.
- `schedule(begin,end)` accepts only `begin == cursor` and `end >= begin`, while active. Windows are half-open `[begin,end)`. Events at end remain pending, including releases; they are processed at the start of the next nonempty window. Initial onsets are pending until the first nonempty window. `[cursor,cursor)` is an explicit successful no-op with an empty owned batch; it neither emits onsets nor changes state. Empty windows with a wrong begin are invalid. Cursor equality and backward-bound validation take precedence: stale, backwards and skipped windows return InvalidWindow without mutation, even while stopped. Otherwise-valid schedules while stopped, including empty ones at the cursor, return Stopped.
- Runtime contains pending absolute onsets and independently owned sounding events. Identity is `(ActivationId, NoteId, absolute onset)`, not pitch or a pointer. Overlaps on the same pitch and gates exceeding multiple loops create distinct events, each with its own off. Finite gates retain their full duration across loop/window boundaries, even when duration equals loop length. SustainedLoop starts once, removes its next onset, and remains sounding until an explicit release command. There is no condition reevaluation/retrigger at loop boundaries.
- At a tick, **all releases precede all onsets**. Each subgroup is ordered by ascending NoteId then original onset tick (onsets have unique NoteId). Sounding inspection state uses the same identity order, independent of authored input order or window partition. This is the pitched-only slice of stable batching; independent rows remain deferred.
- Stop/deactivate are the same command policy at **exactly the cursor**: release every owned sounding event once at that tick, clear pending onsets and sounding state, mark inactive. Pending natural release at that same tick is consumed by stop rather than emitted twice. Stop before the first schedule emits nothing. Repeated stop/deactivate at the cursor succeeds with an empty batch; a different tick is invalid even while stopped. Stop does not imply instant acoustic silence.
- Restart at the cursor works while active or stopped. It validates a fresh activation, emits old releases once, installs a fresh origin/cursor and pending initial onsets, with no sounding events. The new onsets arrive on the next nonempty schedule, so shell concatenation preserves release-before-onset at the restart tick. ID must strictly increase relative to the player's previous activation; IDs are supplied, not generated. The shell must allocate unique ActivationIds across all players sharing a recording/realization sink, without reuse. This requirement avoids collisions across clips with equal NoteIds. IDs need not be contiguous; exhausting the identity space requires a new sink ownership epoch, not wraparound.
- Absolute additions check subtraction bounds before addition. Unrepresentable initial origin + onset returns TimeOverflow at activation/restart. A due finite onset whose off is unrepresentable rejects the **entire requested window**, including any earlier locally staged events, without committing cursor or output. A smaller prefix before that onset can still succeed. Unrepresentable *subsequent* loop onset is instead an explicit exhausted timeline horizon (`nullopt`), since no later onset fits the representable timeline. It never wraps. Events at UINT64_MAX cannot be included in a half-open window (no representable larger end); stop/deactivate may release there. An activation at MAX with onset zero can remain pending until stopped, but cannot be scheduled in a nonempty window. No clamping, subtraction underflow or implicit time narrowing.
- Only Always is executable in T005. **Every authored condition** is validated before activation changes state, including future finite notes and drones. FreshPercent, LatchedPercent and Iteration return UnsupportedCondition; their authored validity is unchanged. Restart validates before releasing old ownership. Probability/history/iteration evaluation is T006, not a silent Always fallback.

State inspection returns an **owned value**, including owned sounding/pending vectors. Event batches are owned vectors of values; no borrowed notes, player references, sink callbacks or host printing enter core. Caller may retain batches after further scheduling, stop or destruction. Supplied composition stays immutable. Window/restart errors return no output batch. Computation stages a private state and batch; allocation exceptions propagate with runtime unchanged. Commit uses nonthrowing standard-allocator vector moves. Stop allocates its complete release batch before clearing state. Caller must arrange recording/adapter capacity before consuming a successful batch; this API does **not** atomically transact with a failing external sink.

### Cost and realization limitations

The scheduler jumps to the next due onset/release; it never traverses empty ticks or loop boundaries without due events. A lone drone/empty clip can advance to MAX in constant event work. The current straightforward scan costs roughly O(D × (N + S + sorting)), where D is due-tick groups, N authored notes and S sounding overlaps; it is not a heap scheduler. Long finite windows produce potentially huge event batches and overlap state. Vectors, Clip copies, state snapshots and staging allocate on the host; bad_alloc is not a typed diagnostic. No hard event-volume bound, real-time allocation, buffer, timing, ISR, DMA, cache or hardware claim is made. A future adapter must bound capacities/backpressure before production playback. MIDI same-pitch gate pairing, voices and sample CUT/stretch capabilities remain device realization concerns.

## Sources and executable coverage

Selectively consumed the accepted core/T003/T004 handoff and P004/P007/P008/P009, not restarted research. Both official guidebooks §3.6, PDF 54 / printed 48, explicitly describe sustained drone behavior; P004's release triggers and ownership/order policy are **inferred fork policy**, not verified official-release source equivalence. P007/P008 batching/history and P009 activation/iteration policies guide the future T006 boundary; no probability acceptance is claimed here.

`tests/core/performance_test.cpp`: 13 added deterministic CppUTest tests covering initial onsets, half-open ends, same-tick off/on ordering independent of authored order, full-loop finite versus sustain, same-pitch overlap and multi-loop ownership/pairing, drones across an enormous empty interval, every split of a 49-tick interval plus unit-window partitions and inserted empty windows, identical final state, stale/backward/skipped/empty windows, stop/deactivate/repeated stop, stop before first onset, restart active/stopped with fresh identities, checked time overflow/transaction rejection, timeline horizon, restart overflow preserving old ownership, all unsupported condition alternatives including drones/future notes, owned authored snapshot and independent edit result.

All **33 existing runtime tests and compile-time guards** remain unmodified in composition_test.cpp and editing_test.cpp. New time/identity compile-time guards are additional. CoreTests and the pinned existing CppUTest remain.

`tests/core/edit_play.cpp`: host executable **and CTest entry CoreEditPlay** enters finite + sustained notes, edits the finite length, asserts undo/redo semantic restoration, schedules two contiguous forward loops into a shell-owned recording sink, then stops. It compares the full expected six-event trace including identity/pitch/velocity and stopped final ownership; mismatches return nonzero. Expected trace: drone on 0, finite on 2/off 6, finite on 10/off 14, drone off 16. Printing is exclusively in this test shell. This is real performance over edited values, not a canned trace generator; active edit publication remains deferred.

CORE-004 coverage is now **partial performance** for Always, sustain-capable recording traces, stop/deactivate/restart and finite gates. Mute/removal/seek/pitch/articulation publication, conditional retries, legacy/sample capability adapters and full release parity are not implemented. CORE-001 host edit/play is demonstrated without production UI/history wiring. No audible output is claimed.

## Executed worker evidence

Environment: Linux container `f3a74f51cf66`, x86_64 on WSL2 kernel `6.18.33.2-microsoft-standard-WSL2`; Ubuntu GCC/G++ 14.2.0 (`14.2.0-4ubuntu2~24.04.1`) with libstdc++ C++23, CMake 3.28.3, Ninja 1.11.1. Debug builds with existing core warnings-as-errors. Build directories below are Git-ignored (verified with git check-ignore).

Exact final configure/build/test commands (each executed for bits 64 and 32; logs `/tmp/t005-{config,build,test}{64,32}.log`):

```sh
cmake -S tests/core -B build-rethink-core-t005-64 -G Ninja -DCMAKE_C_COMPILER=gcc-14 -DCMAKE_CXX_COMPILER=g++-14 -DCMAKE_BUILD_TYPE=Debug -DCMAKE_EXPORT_COMPILE_COMMANDS=ON -DCMAKE_C_FLAGS=-m64 -DCMAKE_CXX_FLAGS=-m64
cmake --build build-rethink-core-t005-64 -j 2
ctest --test-dir build-rethink-core-t005-64 --no-tests=error --verbose
cmake -S tests/core -B build-rethink-core-t005-32 -G Ninja -DCMAKE_C_COMPILER=gcc-14 -DCMAKE_CXX_COMPILER=g++-14 -DCMAKE_BUILD_TYPE=Debug -DCMAKE_EXPORT_COMPILE_COMMANDS=ON -DCMAKE_C_FLAGS=-m32 -DCMAKE_CXX_FLAGS=-m32
cmake --build build-rethink-core-t005-32 -j 2
ctest --test-dir build-rethink-core-t005-32 --no-tests=error --verbose
readelf -h build-rethink-core-t005-64/CoreTests | grep -E 'Class:|Machine:'
readelf -h build-rethink-core-t005-32/CoreTests | grep -E 'Class:|Machine:'
git diff --check
```

| Check | Result / exit | Actual coverage |
|---|---|---|
| Initial 64-bit configure/build | configure pass / 0; build fail / 1 | Test-only nested std::array CTAD error; corrected explicit array type, no test removed. CTest not-run for failed build. |
| Final 64-bit configure/build/CTest | pass / 0 each | CoreTests **46 tests / 1044 checks**, 0 ignored/filtered; CoreEditPlay expected six-event trace; **2/2 CTest entries** |
| Final 32-bit configure/build/CTest | pass / 0 each | Same **46 tests / 1044 checks**, 0 ignored/filtered; CoreEditPlay; **2/2 CTest entries** |
| ELF inspection | pass / 0 | ELF64 x86-64 and ELF32 Intel 80386 |
| Whitespace check | pass / 0 | Tracked diff only, not musical acceptance |
| Complete trusted two-ABI gates, independent review/integration | not-run by worker | core_gate.py read; supervisor owns these checks |
| Instrumented coverage, sanitizers, legacy regression, firmware/audio, hardware timing | not-run / hardware-unverified | Only standalone portable host targets executed; no quantitative coverage claim |

The successful two-ABI runs are worker evidence over the working tree, not supervisor acceptance. No tests were excluded or acceptance weakened. Hardware, active-edit reconciliation and probability remain separate tasks.
