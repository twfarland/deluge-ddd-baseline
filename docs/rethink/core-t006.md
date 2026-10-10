# T006 — explicit original authored conditions in forward playback

Status: independently accepted and integrated at `a4ede005f47896b1894acb2099256c64f8a16aec` in run `20261010T195938Z-7db2a3cc`. Fresh GCC14 C++23 Debug gates passed 60 tests / 5168 checks and CoreEditPlay in each 64-bit and 32-bit ABI, with no ignored/filtered tests and 2/2 CTest entries each. Source/boundary checks passed. Read-only review accepted with one low future-onset test-description gap.

Test-only follow-up: the migrated future-note case now also schedules `[7,8)` and asserts the actual onset at 7 for each original condition alternative, including its exact ticket consumption. This extends beyond the earlier `[0,7)` activation-only prefix. Production source is unchanged from the accepted revision. Follow-up two-ABI execution is pending until recorded separately below. Scope `official-core-4x`. Base revision `27100e3bb67e093682744412019c9972f008f7a0` plus uncommitted T006 changes. No commit, publication, installation or flashing. Accepted P007/P008/P009/P014 are explicit fork policies, **not exact historical-release equivalence**. Research was consumed, not restarted.

## A012 — functional batches and transactional scripted playback

`src/core/performance.hpp` / `.cpp` expose `evaluateConditions(group, absoluteTick, repeatIndex, history, tickets)`. Composition still contains exactly `Always | FreshPercent | LatchedPercent | Iteration`; runtime history is not authored or serialized. The evaluator returns input-indexed pass flags, an owned resulting history snapshot and exact consumed-ticket count. It does not mutate inputs or discover time/randomness/services.

- Batch scope is one playing clip instance and absolute tick. In this pitched-only slice lane identity is chromatic Pitch; ordering is ascending `(Pitch, NoteId)`, independent of authored input/discovery order. Duplicate NoteIds in an evaluator batch are rejected. Clip validation already enforces unique identity. There are no independent rows, mute layers or row loop indices yet.
- Only fresh 5..95% members count toward exclusivity. Every duplicate contributes its weight. Sum=100 uses one ticket and cumulative five-percent-unit weights, selecting exactly one member. Otherwise distinct fresh percentages draw ascending, sharing outcomes among equal percentages. Always, iteration and latched alternatives neither join nor veto exclusivity. Sounding sustains have no pending onset and never enter subsequent batches.
- Latches read the supplied snapshot strictly before the batch tick. Same-tick history is unavailable; future-dated history is an invalid batch. Missing keys draw once per percentage, ascending, after all fresh draws; duplicate latches share it. Known history reads and Always/iteration consume zero tickets.
- Commit is simultaneous: fresh direct > fallback direct > derived complement. Direct colliding percentages both keep their results. Nonexclusive direct p derives inverse history at 100-p only without a direct result there; p50 follows itself. Exclusive represented keys mean any member at that p won, with no exclusive-derived complements. Known latch reads do not advance timestamps; untouched keys retain history.
- `ConditionHistory` has 19 optional `HistoryOutcome(bool, AbsoluteTick)` entries indexed p/5-1. Each player owns its history. Ordinary loops retain it. Stop/deactivate clear it; restart/new activation install empty history and index-zero origin. Publication, seek, project replacement and view/patch commands are not implemented; their broader P008 reset/nonreset requirements are **not claimed**.
- Iteration uses the explicit zero-based evaluator index, passing iff index%M=N-1. The forward player supplies `(absolute onset-origin)/clip length`, with checked 64-bit time. This supplies the clip repeat index for all notes at that tick, not an independent row loop. All 35 original alternatives execute; no probability/iteration conjunction, fill or community condition layer was added.
- A rejected finite or sustained onset advances to the next loop onset. A successful sustained onset clears its pending onset, sounds once, and ceases evaluation/draws until stop/restart. Finite conditions continue at each authored loop onset. All same-tick releases precede onsets, each subgroup sorted by pitched lane then event identity. This deliberately refines T005's NoteId-only ordering to the P007 pitched-lane order; its existing Always tests and self-checking CoreEditPlay trace remain intact.

### Ticket / failure boundary

`std::span<const int>` is checked at the API boundary: every supplied ticket, **including unused suffix**, must satisfy `[0,20)`. Invalid input returns `InvalidTicket`; shortage returns `InsufficientTickets`. There is no implicit/random default ticket. The retained two-argument schedule delegates an empty script, works for Always/iteration/known latches, and explicitly fails when a draw is required. Empty valid windows consume zero tickets, but still validate a supplied script. Invalid-window/stopped checks retain precedence.

The scripted overload returns `ScheduledBatch{events,ticketsConsumed}`. Callers retain the script and advance its offset only on success. A suffix of valid unused tickets is allowed. Replaying each successful window with the remaining script gives the same trace, state and total consumption as one unsplit window. Failures return neither events nor consumed count and leave runtime/cursor/history untouched. Invalid tickets, shortage, invalid evaluator batches and time overflow cannot partially commit earlier staged events or history. Inputs and external script offset are never mutated. Allocation exceptions still propagate with player runtime unchanged; they are not typed diagnostics. External sink failure is not transacted by the core.

### Sources and limitations

Both official guidebooks §3.11, printed 64–65 / PDF 70–71, document probability/latching and iteration. Same-onset membership, collision priority, cold fallback and history reset are accepted fork policy P007/P008 rather than fully specified manual behavior. P009 supplies zero-based index and original 35 alternatives; P014 excludes combined/community semantics. Conditional sustain retry/no-retrigger follows accepted P004 (§3.6, printed 48 / PDF 54). See `sequencing-research.md` and `sequencing-contracts.json` for the existing source/provenance distinctions.

No multiplication, cross-screen, byte codec/import diagnostics, active-edit publication/reconciliation, seek, row mute/independent row loops, session/arrangement shell, device/sample realization or physical UI is implemented here. No full P004/P008 reset/release parity is claimed. Immutable owned Clip snapshots and stop/restart remain T005's boundary. Host vectors, staging and copies allocate; batches/overlaps are unbounded. Ticket suffix checking adds O(script length) validation per call; evaluator duplicate validation is quadratic and scheduling scans due events. This is a small functional host reference, **not bounded real-time, ISR/DMA/cache-safe or timing-verified production playback**. No distribution test or global RNG is used. Future adapters must supply unbiased tickets, bound capacities and define publication/seek lifetimes. Hardware-unverified.

## Executable coverage

`tests/core/condition_test.cpp` adds deterministic CppUTest cases: every exclusive ticket for 50+50 and duplicate/mixed 25+25+50, 30+30+40, 5+90+5; stable pitch/identity ordering; no exclusive complements and any-winner history; shared nonexclusive outcomes and ascending draws; Always/passing/failing iteration/latched nonmembers; cold/known/complement/p50 latches; same-tick snapshot; direct30/direct70 conflicts and fresh-over-fallback; fresh-before-ascending-fallback order; all 35 iteration alternatives in both evaluator and forward player; loop history, instance isolation and stop/restart reset; fresh/latched/iteration sustain retries and no evaluation while sounding; every two-way split plus unit windows/empty windows matching unsplit trace/final state/consumption; shortage, invalid prefix/suffix, duplicate identity, future history and random-then-overflow atomicity.

`tests/core/performance_test.cpp` intentionally replaces the former unsupported-condition rejection case with activation/execution coverage for every formerly unsupported alternative in drones and future finite notes. It is not silently dropped. All other Always performance tests remain; composition/editing tests and `tests/core/edit_play.cpp` are unchanged. CoreEditPlay still asserts its six-event edit/undo/redo/two-loop/stop trace and final state. No new framework.

## Worker execution ledger

Environment: Linux `6.18.33.2-microsoft-standard-WSL2`, x86_64; Ubuntu GCC/G++ 14.2.0 (`14.2.0-4ubuntu2~24.04.1`), libstdc++ C++23, CMake/Ninja Debug with existing core warnings-as-errors. Git ignored both build directories (`git check-ignore`, exit 0). Logs `/tmp/t006-{config,build,test}{64,32}.log`.

Exact configure/build/test commands (executed separately for bits 64 and 32):

```sh
cmake -S tests/core -B build-rethink-core-t006-64 -G Ninja -DCMAKE_C_COMPILER=gcc-14 -DCMAKE_CXX_COMPILER=g++-14 -DCMAKE_BUILD_TYPE=Debug -DCMAKE_EXPORT_COMPILE_COMMANDS=ON -DCMAKE_C_FLAGS=-m64 -DCMAKE_CXX_FLAGS=-m64
cmake --build build-rethink-core-t006-64 -j 2
ctest --test-dir build-rethink-core-t006-64 --no-tests=error --verbose
cmake -S tests/core -B build-rethink-core-t006-32 -G Ninja -DCMAKE_C_COMPILER=gcc-14 -DCMAKE_CXX_COMPILER=g++-14 -DCMAKE_BUILD_TYPE=Debug -DCMAKE_EXPORT_COMPILE_COMMANDS=ON -DCMAKE_C_FLAGS=-m32 -DCMAKE_CXX_FLAGS=-m32
cmake --build build-rethink-core-t006-32 -j 2
ctest --test-dir build-rethink-core-t006-32 --no-tests=error --verbose
readelf -h build-rethink-core-t006-64/CoreTests | grep -E 'Class:|Machine:'
readelf -h build-rethink-core-t006-32/CoreTests | grep -E 'Class:|Machine:'
git diff --check
```

Initial 64-bit configure passed (0); initial build failed (1) on signed percentage index promotions under `-Wsign-conversion -Werror`. Changed divisions/subtractions to unsigned units, without relaxing warnings or tests. CTest was not run for that failed build. Subsequent two-ABI runs passed, including intermediate 59-test runs. Final results: **60 tests / 5168 checks**, 0 ignored/filtered, in each ABI; CoreEditPlay's unchanged six-event trace passed; **2/2 CTest entries** each. Final configure/build/CTest exited 0 each in both ABIs (the configure invocations are the original successful configurations; final build/test reran after the last source/test change). ELF inspection exited 0 and identified ELF64 x86-64 / ELF32 Intel 80386. `git diff --check` exited 0 (tracked whitespace only). Supervisor gates/review/integration are not run by worker. `core_gate.py` was read, not modified or invoked as acceptance. Instrumented coverage, sanitizers, legacy regressions, firmware/audio and hardware timing are not run; no quantitative coverage or audible-equivalence claim.
