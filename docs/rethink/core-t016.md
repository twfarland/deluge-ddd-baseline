# T016 — selected owning-call allocation sweeps

Status: **independently accepted and integrated** at exact candidate `86812aed35192efe14be1b5f404770fce1828413`, task run `20261011T023935Z-37195f32`, bounded batch `20261011T023935Z-732ce8f1`. CORE-018 / readonly P018 is host validation policy, not a new official musical behavior. Worker evidence below remains separate: base `d789af9f98fab2ebbff82789e5f20c2db9500ed4` plus then-uncommitted files. The worker did not commit/publish/flash; the supervisor created and fast-forwarded the exact validated candidate. Trusted fresh ordinary 64/32-bit gates each passed all six targets, **119 tests / 6895 checks plus isolated 2 tests / 1530 checks**. All six direct native sanitized binaries also passed, with 147 selected ordinal failures per configuration; read-only review accepted without findings.

## Changes and isolation

- `tests/core/CMakeLists.txt`: add only the separate `CoreAllocationTests` executable and CTest entry, linking existing `deluge_core` and the existing pinned CppUTest.
- `tests/core/allocation_observer.{hpp,cpp}`: single-threaded, allocation-free observer bookkeeping and RAII counting/failure scope; replacement new/delete linked **only** into the new executable.
- `tests/core/allocation_test.cpp`: two CppUTest tests (observer self-test and the 18 selected owning-call sweeps).
- This ledger. No production source or allocator changed: **no core defect reproduced**. All 119 existing tests and four demo sources unchanged. Protected contracts, queue, scripts, agent context and configuration untouched.

Inspected actual fetched framework at pin `eccbc2190c672e598c1dd2bf5e4295f5ba27aad1`: `CppUTestConfig.h` maps `CPPUTEST_MEM_LEAK_DETECTION_DISABLED` to `CPPUTEST_USE_MEM_LEAK_DETECTION=0`; `MemoryLeakWarningPlugin.cpp` guards global new/delete replacements with that value (including the region at lines 130–429). The existing CMake setting `CPPUTEST_MEM_LEAK_DETECTION_DISABLED ON` therefore disables its global replacements, not merely its new macro. The isolated observer, rather than CppUTest's allocator machinery, intercepts core vector ownership.

### Allocation families and balance

Throwing scalar/array, sized deletes, aligned scalar/array and sized-aligned deletes, and nothrow forms with matching failure-cleanup deletes are implemented. Ordinary new uses `malloc(requested size)` (zero-size normalized to one); delete uses `free`. Aligned new uses `posix_memalign` with the original nonzero size, not `aligned_alloc` size-rounding. There are **no intrusive headers**, custom arenas, private-state hooks, padding added by the observer, or malloc interposition. Allocator-internal alignment rounding and ordinary array cookies remain implementation details; these fixtures do not claim exhaustive over-aligned/array-cookie behavior. ASan sees ordinary allocation boundaries through its malloc/posix_memalign interception. Direct new/free family checking is limited by this intentional malloc-backed replacement; native ASan/LSan still cover bounds/use-after-free/leaks and UBSan covers instrumented undefined behavior.

Static counters record observed attempts, selected 1-based failure hit and live successfully allocated replacement-new blocks. Scope ordinal zero counts only; disarmed mode neither counts nor fails but continues tracking live new blocks. A selected attempt throws `std::bad_alloc` before acquiring a block. Nothrow new translates exceptions to null; the selected core fixtures use throwing allocations. No bookkeeping containers, locks or discovery. Nested arming is rejected by a Debug assertion; concurrency is unsupported. Destructor disarms during unwinding. The self-test directly allocates/deletes a real block, definitely fails ordinal 1 and checks exception disarming/balance, then checks aligned array allocation, alignment and matching cleanup.

Balance means **replacement-new block count**, not bytes, arbitrary malloc allocations, framework malloc ownership, third-party pools or all program memory. Each failed call must return to its immediate live baseline before inspection/assertion copies. The enclosing sweep also checks the baseline after destroying successful results, retries, controls, sentinel and fixtures. Native LSan is independent additional evidence, not interchangeable with this counter.

## Selected fixtures and complete comparisons

Each run freshly builds legal authored values and public runtime states with injection off: an 8-tick clip with a p50 finite note at 0, Always drone at 0, and p50 finite note at 4. Activation followed by `[0,2)` scheduling using an explicit zero-ticket script establishes two sounding voices, finite release ownership, pending heads and nonempty condition history. Caller offset is 1; the remaining immutable script is explicitly passed, never advanced by these owning APIs. History is an actual checked deletion transaction; publication removes the sounding finite note and **produces a release**. Editing separately changes velocity. Repeated planning uses a publicly captured 4-tick cross-screen scope and velocity edit. Condition evaluation combines fresh and latched p50 with real script consumption. Stop/restart produce releases. Preparation/scheduling traverse `[2,13)` with generous explicit limits `{100,100,100}` and produce events/draws; the saved immutable plan comes from the actual bounded engine.

Only the call plus emplacement of its owned expected result is armed. Immutable copy-only prepared plans can copy during this result ownership materialization; those allocations are intentionally included in this tested protocol. Input setup, before snapshots, assertions, comparison inspections, script reconstruction, retry and logging are disarmed. There is no inspection copy inside the measured region except when the **inspection API itself** is the selected operation (`snapshot`, `state`, `batch`).

Before snapshots compare all retained input values: full note vector/Clip (identity, loop, every note property), command count/alternative and complete selected command target/velocity, history before/after, player Clip and complete `PlaybackState` (activation/origin/cursor/active, pending onsets, sounding identities/pitch/velocity/deadlines and history), tickets and external offset, captured scope and complete selected repeated velocity command, all condition onset values and supplied history, plan before Clip/runtime, full actual batch/consumption and checked-adopted replacement Clip/runtime. Comparisons of command payloads are deliberately specific to these one-command fixture alternatives, not a generic command serialization claim.

The plan's private replacement is compared solely through public checked adoption against the saved legal before-player. Complete prepared **outputs** are likewise compared through owned before values, batch/consumption and checked adoption after publicly reconstructing this particular before-player. No source/private-state access is used. After mutable successes, plan inspection uses the original before-player, avoiding an invalid stale adoption on the advanced player.

The successful control must be meaningful/nonempty and observe `M > 0`; all ordinals `1..M` then must actually throw `bad_alloc`, hit the selected ordinal, leave no result engaged and preserve the complete inputs with balanced cleanup. The **same failed inputs** immediately retry disarmed and must equal the actual successful control's complete output and post-call effects. Every nonmutating success must also preserve the original values. Finally fresh fail-at-`M+1` completes without a hit, observes exactly `M`, and equals the actual control output/effects. Counts are observed, never pinned in tests or used as a guessed ceiling. Reports print only after assertions and final destruction balance.

Private work/draws precede some later allocation failures in this corpus: `scheduleImpl` evaluates conditions and updates its private history/consumption before growing output/sounding and processing later groups; this window has accepted probabilistic events and subsequent due ticks. Preparation delegates to this same engine, then materializes owned before/runtime/replacement values **after** successful staged draws. Sweeping all observed allocations includes those later materialization failures. This is source-linked reasoning plus selected sweeps, not a separate private-draw instrumentation hook or exhaustive branch proof.

### Executed counts

Identical observed counts in final ordinary 64-bit, ordinary 32-bit and native sanitized 64-bit runs:

| Operation | M | Actually triggered failures per configuration |
|---|---:|---:|
| clip-create | 1 | 1 |
| edit-notes | 9 | 9 |
| undo | 1 | 1 |
| redo | 1 | 1 |
| repeat-plan | 12 | 12 |
| conditions | 3 | 3 |
| activate | 4 | 4 |
| schedule | 19 | 19 |
| bounded-schedule | 19 | 19 |
| stop | 2 | 2 |
| restart | 6 | 6 |
| publish | 4 | 4 |
| prepare | 42 | 42 |
| prepared-copy | 14 | 14 |
| adopt | 6 | 6 |
| snapshot | 1 | 1 |
| state | 2 | 2 |
| batch | 1 | 1 |
| **Total (18 fixtures)** | **147** | **147** |

Each configuration emitted 18 unique `ALLOCATION_SWEEP` JSON reports with `failures == allocations` and `unchanged`, `balanced`, `sentinel` all true. Thus final three configurations executed 441 selected ordinal failures, 54 controls, 54 M+1 sentinels and 441 immediate retries, in addition to the observer self-test. These totals do not describe all paths/inputs.

## Worker commands and final results

Environment: Linux x86_64, WSL2 kernel `6.18.33.2-microsoft-standard-WSL2`; Ubuntu GCC/G++ `14.2.0-4ubuntu2~24.04.1`, C++23/libstdc++, CMake/Ninja, Debug. All final build directories below were new. Logs reside in ephemeral `/tmp`, not committed deliverables.

Ordinary commands actually executed (configure, build and CTest each returned **0**, independently for each ABI):

```sh
for bits in 64 32; do
  cmake -S tests/core -B /tmp/t016-final-$bits -G Ninja \
    -DCMAKE_C_COMPILER=gcc-14 -DCMAKE_CXX_COMPILER=g++-14 \
    -DCMAKE_BUILD_TYPE=Debug -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
    -DCMAKE_C_FLAGS=-m$bits -DCMAKE_CXX_FLAGS=-m$bits \
    > /tmp/t016-final-config-$bits.log 2>&1
  cmake --build /tmp/t016-final-$bits -j2 > /tmp/t016-final-build-$bits.log 2>&1
  ctest --test-dir /tmp/t016-final-$bits -V > /tmp/t016-final-test-$bits.log 2>&1
done
```

Both ordinary ABIs: **6/6 CTest entries passed**, zero failures. `CoreTests`: **119 tests / 6895 checks**; `CoreAllocationTests`: **2 tests / 1530 checks**. Both had zero ignored/filtered tests. Four demos passed their unchanged self-checks.

Native sanitizer commands actually executed (configure/build **0**; each of six direct binaries **0**):

```sh
cmake -S tests/core -B /tmp/t016-final-san64 -G Ninja \
  -DCMAKE_C_COMPILER=gcc-14 -DCMAKE_CXX_COMPILER=g++-14 \
  -DCMAKE_BUILD_TYPE=Debug -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
  '-DCMAKE_C_FLAGS=-m64 -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer' \
  '-DCMAKE_CXX_FLAGS=-m64 -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer' \
  '-DCMAKE_EXE_LINKER_FLAGS=-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer' \
  > /tmp/t016-final-config-san.log 2>&1
cmake --build /tmp/t016-final-san64 -j2 > /tmp/t016-final-build-san.log 2>&1
for target in CoreTests CoreEditPlay CoreLiveEditPlay CoreBoundedPlay CoreHandoffPlay CoreAllocationTests; do
  arg=
  case $target in CoreTests|CoreAllocationTests) arg=-v;; esac
  ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 \
  UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 LSAN_OPTIONS=exitcode=23 \
    /tmp/t016-final-san64/$target $arg > /tmp/t016-final-san-$target.log 2>&1
done
```

Sanitized `CoreTests`: **119 / 6895**; `CoreAllocationTests`: **2 / 1530**, zero ignored/filtered, 18 reports. Demo self-checks: CoreEditPlay six events; CoreLiveEditPlay eight; CoreBoundedPlay six and stopped state; CoreHandoffPlay six exact events, three tickets and complete final state. No sanitizer diagnostics or leaks reported. No suppression files, disabling attributes/options or `detect_leaks=0` used. Direct execution avoids CTest environment overrides.

Worker diagnostic `python3` parsed all three logs: 18 reports / 147 allocations and failures each; all 53 sanitizer compile commands contained all three required sanitizer flags. `readelf -d /tmp/t016-final-san64/$target` exited 0 for all six and showed both `libasan.so` and `libubsan.so`. These worker inspections are **not** the independent trusted source-graph/runtime gate.

### Development results/failures

- Initial development configure/build and direct isolated run in `/tmp/t016-inspect` succeeded: 2 tests / 1494 checks; earlier ordinary `/tmp/t016-ordinary-{64,32}` runs passed 6/6 each, and `/tmp/t016-sanitized-64` built and passed all six direct runs with leak detection enabled. These precede final added meaningful-output and full-lifetime balance assertions; final results above supersede them.
- One subsequent development compilation failed (exit **1**) because a new meaningful-player assertion tried `.notes()` on an rvalue owned Clip snapshot. The API deliberately deletes that access. Fixed only the test by retaining the snapshot in a local lvalue; the next development build/run exited **0**, 2 / 1530. No core/API weakening.
- First ad-hoc log/flag diagnostic used `python`, unavailable in this image (shell diagnostic `python: command not found`, no analysis ran). Repeated with `python3`, exit **0**, results above. No environment installation or protected-script alteration.

## Trusted execution, review and exact integration

The supervisor ran mounted `/trusted/gates.py core-faults --root /workspace` at exact candidate `86812aed35192efe14be1b5f404770fce1828413`, exit 0. Boundary/includes, pinned CppUTest, actual compile-source graph, fresh ordinary Debug 64/32-bit configure/build/verbose CTest all passed. Both ordinary builds ran **6/6 CTest entries**, CoreTests **119 / 6895**, CoreAllocationTests **2 / 1530**, all four unchanged demos; no ignored/filtered tests. Actual CTest logs each contained all 18 positive allocation sweeps, 147 selected failures and successful preservation/balance/sentinel evidence.

The trusted native sanitizer build independently configured/built every target, validated actual compile-source flags and linked ASan/UBSan runtimes, and directly ran all six binaries under trusted options with leak detection enabled: all exit 0, same framework/check/matrix results, no sanitizer diagnostics from tested binaries. Trusted compiler controls first produced clean exit **0**, actual UAF exit **23** with heap-use-after-free diagnostic, signed-overflow exit **1** with UBSan diagnostic, and unreachable leak exit **23** with LeakSanitizer diagnostic. Those intentional diagnostic/nonzero controls are successful tooling checks, not tolerated application failures. Logs: `.agent-runs/20261011T023935Z-37195f32/attempt-0/gates/{stdout,stderr}.log`; full control evidence at stdout lines 670–756. Initial isolated operator preflight is separate evidence and used default nonzero exits; trusted controls used LSAN_OPTIONS=exitcode=23.

Read-only review accepted without findings after inspecting complete P018, actual observer/tests/core ownership, pinned allocator guards, selected-case comparisons/ordinals/retries, compile/link evidence and direct sanitizer runs. It did not rerun tests. Its supplied truncated gates.log omitted the raw tool controls; it explicitly relied on trusted execution plus inspected gate implementation for them. The parent subsequently inspected the full raw log and confirmed each actual control/status/diagnostic. Do not claim the reviewer personally saw unavailable raw output. Review receipt: the same run's `attempt-0/review.json`.

The parent verified the exact original base/candidate HEAD and protected-policy digest, then fast-forwarded without merge/rebase. Batch stopped at one-task limit after **1298.063 seconds**, no active child and complete observed usage: **38 requests / 1,283,065 tokens / reported cost $0.5443556**. No supervisor repair. Worker development failures remain above. Reported pricing is not a hard billing guarantee. Normal container absence/scoped credential deletion/released JSON lease are separately verified; no crash/overnight/security durability implication. Profile preparation passed **101 Python tests on Windows and Linux**, including held-out mandatory target/operation/ordinal/probe/flag rejection tests. Planning: 16 tasks / 18 scenarios, not executable coverage.

## Acceptance boundary and limits

Worker runs, trusted gates, review and integration are distinct evidence. The worker did not execute trusted tool controls or claim supervisor acceptance; its base-era pending wording is superseded only by the independently recorded results above. No legacy/firmware/device execution is inferred.

Selected-fixture observed-ordinal exhaustion only: no coverage percentage, all-input/all-branch proof, actual OS exhaustion, concurrent control, arbitrary malloc/pool fault coverage, arbitrary sink transaction, globally one-shot plans or crash durability. Host owning APIs still allocate. No allocation-free RT, measured timing/CPU/bytes, DMA/cache/ISR, physical audio, firmware equivalence or device proof. 32-bit sanitizers, alternate compilers, ARM/QEMU, firmware and hardware **not run / hardware-unverified**. No publishing/flashing.
