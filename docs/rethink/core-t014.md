# T014 — bounded forward scheduling and shell backpressure

Status: **independently accepted and integrated** at exact candidate `b578b687d991c99ac4c3bbbc47713663ba7d8897`, task run `20261011T010124Z-115c4629`, bounded batch `20261011T010124Z-e31269c2`. Trusted fresh GCC14 Debug 64/32-bit gates each passed **105 tests / 6201 checks**, 0 ignored/filtered, and all THREE demos (**4/4 CTest entries**). Separate read-only review accepted without findings. Worker evidence below remains separate: base `2f196f9ca0effa6d5bf3439ed0aa580dc1a4c58a` plus then-uncommitted T014 changes. The worker did not commit/publish/flash; the supervisor created and fast-forwarded the exact validated candidate. All 87 prior tests and both prior demos remain unchanged; 18 new tests and CoreBoundedPlay are additional.

Read the complete readonly `.agent-context/scheduling-limits-policy.md` P016, task context, AGENTS.md, rethink README/scope/architecture/behavior, existing performance implementation, performance/condition fixtures and tests selectively, and P015 publication contract/ledger/demo selectively. Protected contracts, queue, scripts, policy and agent context are unchanged. Only `src/core/`, `tests/core/`, `docs/rethink/` are changed.

## A015 — explicit finite scheduling, same transaction

P016 is a reversible **fork policy**, not an official historical behavior claim. Manual-linked drone/probability/iteration intent remains CORE-004/007/008/009 (official guidebooks PDF 54/70–71, printed 48/64–65). Capacity semantics and backpressure are P016; publication remains P015. No new manual provenance is asserted.

`SchedulingLimits{events, sounding, dueTicks}` and
`ClipPlayer::scheduleBounded(begin, end, tickets, limits)` are declared in `src/core/performance.hpp`. All counts are nonnegative `std::size_t`, the same type as container/span sizes. Zero is a real finite bound; `SIZE_MAX` is still a finite bound, never an unlimited sentinel. There is no wider-to-narrower size conversion inside scheduling. Callers must supply representable counts (brace initialization rejects narrowing); external numeric parsing/conversion is not a core discovery responsibility. The bounded work counter is checked against the cap **before increment**, including at `SIZE_MAX`, so it cannot wrap. Ticket consumption remains bounded by the explicit script span.

Both original `schedule` overloads remain explicitly **unbounded host conveniences**; they delegate to a common private scheduler with no limits, not a silently increased finite limit. No wrapper calls unbounded scheduling and rejects its fully constructed batch. No additional API/framework, callback, clock, RNG, UI, filesystem or legacy service dependency is introduced.

### Precedence and atomicity

Validation, before any bounded processing:

1. `InvalidWindow`: begin must equal cursor; end must not precede begin.
2. `Stopped`: active instance required, including empty windows.
3. `InvalidTicket`: validate **all** supplied tickets, including unused suffix, exactly as before.
4. `SoundingLimit`: already-retained sounding size exceeds entry cap. This rejects **before state copying**, including empty windows and windows whose first releases would otherwise reduce ownership.
5. Otherwise empty valid windows succeed with empty events/zero draws/zero work and unchanged state.

Processing is chronological rather than a global preflight over all future errors. At each earliest due absolute tick:

- `DueTickLimit` is checked before processing the group, so it wins over that group's potential Off/On limit, ticket shortage or finite-release overflow. Failed conditions and release-only groups count one group each. Simultaneous Off/On is one group, not two work units.
- Offs remain first in existing pitched-lane/identity order; `EventLimit` is checked **before each output push**, including Offs. An exhausted Off capacity can therefore precede condition evaluation errors later in the same group.
- Releases are erased from private sounding state before accepted On ownership is considered. Conditions use the existing simultaneous pre-tick history/iteration evaluation. Ticket shortage/invalid condition batch is returned at evaluation, before On checks.
- For each accepted On, existing checked finite-release arithmetic runs first (`TimeOverflow`); then **EventLimit → SoundingLimit** is the tie-breaking order, each checked before its vector grows. Conditional failures do not consume event or sounding capacity. Releases free slots for same-tick accepted onsets; sounding never momentarily exceeds the cap.
- An earlier chronological error wins over later groups' errors. No global ranking of all possible future errors is claimed.

All work after validation uses private runtime/output staging. A typed failure returns only `unexpected<PlaybackError>`: **no batch, no partial `ticketsConsumed`, no mutation of cursor, history, ownership or pending heads**. Tests compare complete runtime and snapshot before/after failures, including after privately staged events and draws. Input scripts are immutable; the shell advances offsets only after success. The only runtime commit is the existing final state move. Ordinary allocation exceptions still propagate with unchanged runtime; they are not typed capacity errors or allocation-free RT results. No allocation-failure injection was run.

### Bounds and preserved invariants

- Off and On both consume the event cap for this call. No Off is dropped. Output vector size cannot exceed the event bound. Retained sounding ownership cannot exceed its cap after any processed group or on success. Work counts distinct processed due absolute ticks, even if the group yields no output.
- Half-open contiguous windows, deterministic pitched-lane/NoteId/onset order, fresh/shared/exclusive/latch/complement history rules, zero-based iteration, exact ticket consumption and conditional-sustain retry/suppression are unchanged.
- No implicit partial success, cursor rebasing, skipped heads, discarded releases, truncation or resumable batch. A failed window can be retried with larger explicitly supplied limits or a smaller contiguous prefix from the same cursor. Caps are per call; sounding ownership is retained, not reset per window.
- Empty clips and already-sounding sustains find no due groups and can advance directly over enormous idle spans, including to `UINT64_MAX`. No artificial per-loop traversal was added. Subsequent onset horizons remain optional/null on overflow; representable pending `UINT64_MAX` heads cannot appear inside any representable nonempty half-open window. Finite release overflow remains an atomic error.
- Stop/restart/deactivation/publication are unchanged **unbounded owned commands**, not covered by these caps. P015 may itself release ownership at the cursor; the following bounded schedule sees the reconciled state and does not duplicate those Offs.

## Executable coverage

`tests/core/bounded_test.cpp` adds 18 pinned-CppUTest tests for:

- All three bounds at zero/exact/one-below; maximum representable counts; empty/huge idle windows.
- Already oversized retained state at empty and release windows; simultaneous Off/On slot reuse and one due group; overlapping finite ownership across calls.
- Silent failed fresh probability, failed iteration and conditional-sustain retries exhausting work under zero-output limits; a successfully sounding sustain traversing a huge remaining span without artificial work.
- Complete error atomicity after earlier staged events/draws for each cap; full-script invalid ticket validation/precedence, shortage, finite release overflow after staging, overflow versus On cap precedence.
- Half-open MAX horizons and owned batch lifetime after player destruction.
- Large-cap bounded versus unbounded equality at **every split 0..33**, with finite overlaps, iteration, fresh/latched conditions and conditional sustain: combined trace, ticket consumption and full final state.
- Failed larger windows retried through smaller explicit contiguous prefixes (script offset advanced only on success), and same-window larger-work-cap retry.
- P015 publication/history/old finite promises integrated with bounded failures/prefix retries versus unbounded scheduling; natural cursor publication releases freeing capacity, with no duplicate Off and unchanged publication input.

Every prior test file and both prior demo sources remain unchanged; existing immutable CppUTest pin `eccbc2190c672e598c1dd2bf5e4295f5ba27aad1` remains. No new test framework or ignored/removed acceptance tests.

`tests/core/bounded_play.cpp` is the actual **CoreBoundedPlay executable/CTest entry**, not a canned trace. Its shell recording sink reserves two pending slots and six archive slots up front, derives the event cap from remaining pending capacity, and exercises:

1. A blocked `[0,17)` call: no recording append or runtime adoption.
2. An explicitly chosen successful `[0,8)` prefix: one On occupies a slot.
3. A blocked `[8,9)` Off/On call with only one remaining slot: recording and runtime unchanged.
4. Caller drain/refill, then explicit retry of the same window with two slots.
5. Caller drain/refill and the remaining contiguous window, comparing full running trace/state against unbounded playback.
6. A separately owned/unbounded stop with shell capacity explicitly available; assert all six exact events and the complete stopped state/snapshot.

The declared trace is On 0, Off/On 8, Off/On 16, Off 17, paired by exact identity. Any mismatch returns nonzero. CoreEditPlay (six events) and CoreLiveEditPlay (eight events) remain separate regression executables. The demo does **not** transact with an arbitrary failing sink: core success commits runtime; later application output/adoption failure is a separate concern.

## Actual worker commands/results

Environment: Linux `6.18.33.2-microsoft-standard-WSL2`, x86_64 GNU/Linux; Ubuntu GCC/G++ **14.2.0** (`14.2.0-4ubuntu2~24.04.1`), libstdc++ C++23, CMake **3.28.3**, Ninja **1.11.1**. Base exact revision above, uncommitted implementation/tests. Fresh build directories `/tmp/t014-core-64` and `/tmp/t014-core-32` did not previously exist.

The following exact commands ran with literal bits **64** and **32** (logs redirected as shown):

```sh
cmake -S tests/core -B /tmp/t014-core-${bits} -G Ninja \
  -DCMAKE_C_COMPILER=gcc-14 -DCMAKE_CXX_COMPILER=g++-14 \
  -DCMAKE_BUILD_TYPE=Debug -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
  -DCMAKE_C_FLAGS=-m${bits} -DCMAKE_CXX_FLAGS=-m${bits} \
  > /tmp/t014-config${bits}.log 2>&1
cmake --build /tmp/t014-core-${bits} -j 2 > /tmp/t014-build${bits}.log 2>&1
ctest --test-dir /tmp/t014-core-${bits} --no-tests=error --verbose \
  > /tmp/t014-test${bits}.log 2>&1
```

The 64-bit configure/build/CTest ran promptly after initial implementation: **103 tests / 6170 checks**, all three demos, 4/4 entries. Two additional hardening tests (cap failure after earlier draws and cursor-publication release capacity) then ran in the final native rebuild and fresh 32-bit build. No configure/build/test failures occurred. After the final API comment clarification, both ABIs were rebuilt/retested again with identical final results. Final commands:

```sh
cmake --build /tmp/t014-core-64 -j 2 > /tmp/t014-build64-final.log 2>&1
ctest --test-dir /tmp/t014-core-64 --no-tests=error --verbose \
  > /tmp/t014-test64-final.log 2>&1
cmake --build /tmp/t014-core-32 -j 2 > /tmp/t014-build32-final.log 2>&1
ctest --test-dir /tmp/t014-core-32 --no-tests=error --verbose \
  > /tmp/t014-test32-final.log 2>&1
```

| Worker execution | Exit/result | Targets covered |
|---|---|---|
| Fresh 64-bit configure, initial build/CTest | 0 each / pass | 103 tests / 6170 checks, all THREE demos, 4/4 CTest entries |
| Final 64-bit rebuild/CTest | 0 each / pass | **105 tests / 6201 checks**, 0 ignored/filtered; all THREE demos, **4/4** |
| Fresh 32-bit configure/build/CTest and final rebuild/CTest | 0 each / pass | **105 tests / 6201 checks**, 0 ignored/filtered; all THREE demos, **4/4** |
| ELF header inspection | 0 / pass | All four targets ELF64 x86-64 versus ELF32 Intel 80386 |
| `git diff --check` | 0 / pass | Whitespace only |
| Trusted gates / independent review / integration | **not-run by worker; pending** | Supervisor-owned; worker execution is not acceptance |

Additional executed inspection commands:

```sh
git rev-parse HEAD
uname -srmo
g++-14 --version | head -1
cmake --version | head -1
ninja --version
for bits in 64 32; do
  for target in CoreTests CoreEditPlay CoreLiveEditPlay CoreBoundedPlay; do
    echo "$bits $target"
    readelf -h /tmp/t014-core-$bits/$target | grep -E 'Class:|Machine:'
  done
done
git diff --check
git diff --stat
git diff -- src/core/performance.hpp src/core/performance.cpp tests/core/CMakeLists.txt
git status --short
```

Worker self-inspection checked local staging, counter arithmetic, validation/error precedence, no unbounded pre-run, release-before-On capacity reuse, owned outputs and permitted file scope. This is **not independent review**. Supervisor still requires trusted fresh GCC14 Debug 64/32-bit gates registering/running CoreTests and all THREE demos, plus separate review at its exact candidate revision. No trusted receipt has been inferred or fabricated.

## Trusted execution, independent review and integration

The supervisor independently executed mounted `/trusted/gates.py core-bounded-play --root /workspace` at exact candidate `b578b687d991c99ac4c3bbbc47713663ba7d8897`, exit 0. Boundary/include/actual compile-source checks, immutable CppUTest pin, fresh 64/32-bit C++23 probes and mandatory actual registration of all four targets passed. Each fresh ABI configure/build/verbose CTest exited 0: **105 tests / 6201 checks**, 0 ignored/filtered, and CoreEditPlay/CoreLiveEditPlay/CoreBoundedPlay, **4/4 entries**. Complete logs: `.agent-runs/20261011T010124Z-115c4629/attempt-0/gates/{stdout,stderr}.log`.

Read-only review inspected protected P016, task/evidence/gate records, complete diff, actual scheduler/header/tests, recording-sink executable and prior demos. It accepted without findings. It specifically challenged incremental enforcement, silent condition work, oversize entry, Off/On reuse, atomic staging/draws, equivalence and retries with publication/history. It did not run commands; allocation-failure atomicity was assessed structurally, not fault-injected. Receipt: the same run's `attempt-0/review.json`.

The parent verified clean exact HEAD/original parent and fast-forwarded `rethink/core-first`; no rebase, merged candidate or inferred acceptance. The batch stopped at its one-task limit after **1024.906 seconds**, no active child, complete observed usage: **28 requests / 818,410 tokens / reported cost $0.4270552**. No repair was needed. Reported pricing is not a hard billing guarantee. Normal container absence/scoped-copy deletion/released JSON lease are separately verified; crash/overnight/device durability is not implied.

Protected-profile preparation passed **93 Python tests on Windows and Linux**, including held-out rejection of any missing required CTest target. Planning: 14 tasks / 16 scenario specifications, not executable coverage. Legacy regression/firmware/device targets were not silently rerun by this core increment.

## Explicit limitations

These bounds cover due-group processing, output event count and retained sounding growth only. They do **not** bound total CPU instructions, authored note count, scans/sorts/group evaluation, complete supplied-ticket validation, snapshot/runtime copying, vector capacity allocation, heap behavior, wall-time or the cost of even searching for the next due tick. No allocation-free RT, ISR/DMA/cache, audio timing, concurrent publication/device adoption or sink transaction claims. The shell must reserve release/adoption/recording capacity separately for unbounded commands and must not drop an Off.

CORE-016 gains host capacity/atomic retry/backpressure coverage. CORE-004/007/008/009/015 gain only integration of existing host behavior with bounds; mute/seek/row loops, multiplication, persistence, production physical interaction, synthesis/device adapters and historical parity remain outside this task. Sanitizers, fault injection, measured coverage instrumentation/percentages, legacy regression, firmware, audio and physical-device testing are **not-run**; **hardware-unverified**. No policy or acceptance weakening to make tests pass.
