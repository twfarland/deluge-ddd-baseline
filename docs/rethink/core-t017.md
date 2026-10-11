# T017 — allocating head-only forward reposition

Status: **independently accepted and integrated** at exact candidate `84154e5ec021c6ebcaa7d2d2913d2489f8981954`, task run `20261011T032350Z-78315147`, bounded batch `20261011T032350Z-33e70bde`. Trusted fresh ordinary 64/32-bit gates each passed **7/7 targets, 133 core tests / 7208 checks plus isolated 3 / 1652**. All seven direct native ASan/UBSan/LSan binaries passed, 19 reports / 153 selected ordinal failures per configuration; separate read-only review accepted without findings. Worker evidence below remains separate: base `3720524cfdcd40a7322dbd61c02f9c046ba3e190` plus then-uncommitted outputs. The worker did not commit/publish/flash/install services; the supervisor created and fast-forwarded the exact validated candidate. Protected policy/harness/queue/context and old test/demo sources stayed unchanged.

## Contract and implementation

Readonly P019 (`.agent-context/reposition-policy.md`, also `reposition-contract.md`) governs this slice; P015/P016/P017/P018 remain intact.

- `src/core/performance.hpp`: distinct checked `MusicalPosition` accepts the nonnegative uint64 range using existing boundary conventions; no implicit interchange with `AbsoluteTick`. One default-zero `PlaybackState::musicalOrigin` scalar is appended after history. Existing aggregate/default activation semantics survive; defaulted complete equality includes the anchor (including cycle differences at equal phase).
- At physical tick t, musical position is checked `musicalOrigin + (t-origin)`. Physical cursor, event identities, histories and finite promises remain physical ticks. Phase/iteration derive from the musical value, not physical elapsed ticks alone.
- `repositionClip(current, at, destination, newActivation)` is a functional owned proposal, not a mutable command or unchecked runtime factory. Validation precedence: InvalidCursor, ActivationNotIncreasing, TimeOverflow. Active/stopped and equal-destination requests create a fresh active instance at the physical cursor, with unchanged authored Clip, supplied musical anchor and empty history/ownership. Releases pair every old voice exactly once in existing deterministic order, including a finite release due at cursor. No tickets, condition evaluation, On or chase during reposition; next actual nonempty scheduling owns all new starts.
- First offsets use anchor phase and subtraction/remainder arithmetic, without skipped-loop scanning or negative origins. Initial physical alignment overflow rejects atomically; an unrepresentable logical head is exhausted/null. Normal loop advance never rebases either anchor or clears history.
- `src/core/performance.cpp`: the actual shared bounded/unbounded scheduler now evaluates musical iteration, rejects unrepresentable NONEMPTY mapped end after existing entry/empty checks, checks both finite-release clocks before accepted On growth/caps, and exhausts subsequent heads at either horizon. All staged events/draws are private on failure. Empty windows and explicit horizon releases remain legal under existing rules. Restart calls normal activation and resets musical zero.
- P015 publication uses the same initial phase offset, preserves both anchors, history and old voice promises, and computes future alignment without loop scanning. The initial physical check still precedes sustained suppression; logical exhaustion is preserved. P017 adoption already compares complete defaulted `PlaybackState`, so it now also guards the scalar on empty plans and same-phase/different-cycle states.

This is a narrow extension to existing owned performance state, not a second scheduler, transport framework, global clock/RNG or device service.

## New executable evidence

`tests/core/reposition_test.cpp` adds **14** focused tests; old **119 tests / 6895 checks**, four demo sources, two allocation tests, 18 old allocation fixtures and the observer are unchanged. New tests cover checked types/range, phase/cycle at physical zero, selected iteration/wraps, no finite/drone chase, exact overlapping/sustain/cursor-due releases, stopped/repeated reposition, owned lifetime, complete input state preservation, cursor/activation/physical overflow guards, mapped end/release/head horizons, empty/entry validation precedence, explicit retry, all 26 two-way partitions with scripted probability and bounded/unbounded equivalence, publication/undo/history/promises/mapped iteration, initial physical publication overflow with a retained sustain, restart/zero destination and prepared adoption including empty cycle-sensitive guards. All factories in final tests use legal domain values.

`tests/core/reposition_play.cpp` builds **CoreRepositionPlay**, the seventh CTest entry. Actual old probabilistic playback is prepared/adopted, then an actual reposition at physical cursor 2 to musical destination 12 (cycle 1, phase 4) releases old finite/drone ownership. A fixed ten-slot shell sink refuses those materialized releases before any write, with complete player/sink/script/owner assertions, then accepts the SAME proposal before nonthrowing unique ownership swap. Actual mapped bounded preparation/adoption emits iteration at destination, later aligned drone/finite heads, then explicit stop. It asserts ten declared exact events, three consumed tickets and complete running/stopped Clip/runtime/history/anchor. This particular sink is atomic because preflight precedes fixed-slot nonthrowing assignments and there are no callbacks. It is not a generic sink rollback, concurrency or device timing proof.

`tests/core/reposition_allocation_test.cpp` is linked only into existing **CoreAllocationTests**. It reuses the unchanged real observer, with legal nonzero-anchor before-state containing sounding/history/pending values. Measured region is the actual owning reposition/result materialization, not assertions or setup. All observed failures assert bad_alloc, no returned result, complete input preservation, live block balance and immediate same-input control-equivalent retry; M+1 matches the full successful output. Full fixture/result destruction is balanced too.

Final counts in **each** ordinary ABI and native sanitized configuration:

| Operation | Observed allocations / failures |
|---|---:|
| reposition | 6 |
| clip-create | 1 |
| edit-notes | 9 |
| undo | 1 |
| redo | 1 |
| repeat-plan | 12 |
| conditions | 3 |
| activate | 4 |
| schedule | 19 |
| bounded-schedule | 19 |
| stop | 2 |
| restart | 6 |
| publish | 4 |
| prepare | 42 |
| prepared-copy | 14 |
| adopt | 6 |
| snapshot | 1 |
| state | 2 |
| batch | 1 |

**19 distinct reports / 153 actual failures per configuration**, 459 across three configurations. No allocation count is pinned in test code. Balance observes replacement-new blocks, not arbitrary malloc/pools/bytes; unchanged observer limitations (including malloc-backed override allocation-family checks) remain. Selected successful-call ordinal coverage is not all inputs/branches, OS exhaustion or a coverage percentage.

## Executed worker commands and results

Environment: Linux x86_64 container on `6.18.33.2-microsoft-standard-WSL2`, Ubuntu GCC/libstdc++ **14.2.0** (`g++-14` package `14.2.0-4ubuntu2~24.04.1`), C++23, Ninja, existing pinned CppUTest `eccbc2190c672e598c1dd2bf5e4295f5ba27aad1`. Build directories were initially fresh. After adding final edge cases, incremental rebuilds and all tests were rerun. Logs are ephemeral `/tmp` worker evidence, not trusted receipts.

Ordinary configurations actually executed (configure/build/CTest **exit 0** for both ABIs; final build and test reruns **exit 0**):

```sh
for bits in 64 32; do
  cmake -S tests/core -B /tmp/t017-$bits -G Ninja \
    -DCMAKE_BUILD_TYPE=Debug -DCMAKE_C_COMPILER=gcc-14 -DCMAKE_CXX_COMPILER=g++-14 \
    -DCMAKE_C_FLAGS=-m$bits -DCMAKE_CXX_FLAGS=-m$bits > /tmp/t017-config$bits.log 2>&1
  cmake --build /tmp/t017-$bits -j4 > /tmp/t017-build$bits.log 2>&1
  ctest --test-dir /tmp/t017-$bits -V > /tmp/t017-test$bits.log 2>&1
done
```

Final ordinary results: **7/7 CTest entries**, CoreTests **133 tests / 7208 checks**, CoreAllocationTests **3 tests / 1652 checks**, zero ignored/filtered, all five demos exit 0. The old tests are retained, not replaced by a reduced acceptance set.

Native sanitizer configure/build commands actually executed (**exit 0**; final rebuild **exit 0**):

```sh
cmake -S tests/core -B /tmp/t017-san64 -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug -DCMAKE_C_COMPILER=gcc-14 -DCMAKE_CXX_COMPILER=g++-14 \
  '-DCMAKE_C_FLAGS=-m64 -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer' \
  '-DCMAKE_CXX_FLAGS=-m64 -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer' \
  '-DCMAKE_EXE_LINKER_FLAGS=-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer' \
  -DCMAKE_EXPORT_COMPILE_COMMANDS=ON > /tmp/t017-configsan64.log 2>&1
cmake --build /tmp/t017-san64 -j4 > /tmp/t017-buildsan64.log 2>&1
for t in CoreTests CoreEditPlay CoreLiveEditPlay CoreBoundedPlay CoreHandoffPlay CoreAllocationTests CoreRepositionPlay; do
  ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 \
  UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 LSAN_OPTIONS=exitcode=23 \
  /tmp/t017-san64/$t > /tmp/t017-san-$t.log 2>&1
done
```

Final **seven direct binaries each exit 0**, same framework counts and 19 reports; no application sanitizer diagnostics reported. No suppressions, disabled instrumentation, leak disabling or CTest environment overrides. Worker Python inspection of JSON logs confirmed 19 unique positive reports, each allocations=failures and all preservation/balance/sentinel fields true, total 153, in both ordinary logs and sanitized allocation log (**exit 0**). Inspection of `/tmp/t017-san64/compile_commands.json` found all **56** compile entries carrying the three required flags (**exit 0**). `readelf -d /tmp/t017-san64/$t` for all seven showed **libasan.so.8 and libubsan.so.1** (**exit 0**).

Independent sanitizer clean/UAF/overflow/leak controls were **not rerun by this worker**; they and fresh exact-candidate builds/source-graph/runtime/report checks belong to the supervisor's trusted `core-reposition` gate. Readonly inspection confirmed the protected harness already supplies `extra_targets=("CoreRepositionPlay",)` and `extra_operations=("reposition",)` while retaining T016 defaults. No trusted-script modification was needed or made. No trusted/review/integrated acceptance claimed here.

### Development failures and corrections

- First new-test build exited **1**: CppUTest CHECK does not accept expected/optional explicit bool conversions. The new sources route their local CHECK spelling to framework CHECK_TRUE (which explicitly converts), preserving normal assertions and diagnostics; old sources remain untouched. Subsequent build/tests passed.
- Initial local seven-target runs passed **130 / 7177** plus **3 / 1652** before three extra edge tests were added. Those results are superseded by the final counts above.
- One added publication fixture attempted an illegal nonzero sustained onset and dereferenced a failed checked factory. The resulting development runs hung; all three tool invocations timed out at **200 seconds**. This was a test defect, not accepted domain behavior. Replaced that NEW fixture with legal onset-zero sustain plus an inserted finite head causing initial physical publication overflow; final complete runs passed. No old test or policy was weakened or removed.
- A combined diagnostic command timed out at **20 seconds** during `git diff --check` after readonly harness grep; it did not run its later environment/report checks. Those environment/report/runtime checks were rerun separately and exited 0 as above. No claim that the timed-out diff check passed.

## Trusted execution, read-only review and integration

The supervisor independently ran mounted `/trusted/gates.py core-reposition --root /workspace` at exact candidate `84154e5ec021c6ebcaa7d2d2913d2489f8981954`, exit 0. Boundary/include/actual-source checks, immutable CppUTest pin, fresh GCC14 Debug ordinary 64/32-bit configure/build/verbose CTest and all seven actual registrations passed. Each ABI: **133 tests / 7208 checks**, isolated **3 / 1652**, 0 ignored/filtered, five real demos, **7/7 CTest entries**. Both actual CTest logs emitted all 19 positive ordinal reports: 153 failures with preservation/balance/sentinel assertions. The old 119 tests/two allocation tests/four demos remain unchanged independent evidence.

Native sanitized configure/build, actual compile graph/flags, linked ASan/UBSan runtimes and seven direct trusted commands under enabled leak detection all passed, exit 0, same checks/reports and no application diagnostics. Independent tool controls: clean **0**, actual UAF **23** with ASan heap-use-after-free diagnostic, signed overflow **1** with UBSan diagnostic, unreachable leak **23** with LeakSanitizer diagnostic. Intentional control failures establish enabled detection; none is a tolerated application failure. Logs: `.agent-runs/20261011T032350Z-78315147/attempt-0/gates/{stdout,stderr}.log`; actual controls at stdout lines 728–814.

Read-only review accepted without findings after inspecting complete P019, patch, new tests/demo, production clock/horizon/publication/adoption code, checked construction, observer/linking and ordinary/native execution evidence. It did not execute commands. Its supplied tail log omitted raw controls/configuration, so it explicitly relied on trusted gate result/implementation for those; the parent inspected full raw output and confirmed controls. It did not independently re-inspect manuals/historical excerpts; parent preparation did and verified all three local source excerpts against exact historical Git bytes (`.agent-runs/bootstrap/reposition-source-check.json`). Exact official-release equivalence remains unverified. Review: the same run's `attempt-0/review.json`.

Parent verified original base/candidate head and protected policy digest before exact fast-forward, no rebase/merge/inferred acceptance. Batch stopped at one-task limit after **1350.922 seconds**, no active child, complete observed usage: **40 requests / 1,582,905 tokens / reported cost $0.6033108**. Fresh per-role timeout was explicitly 1800 seconds for this cross-cutting slice; global one-task/7200-second/4-million-token/80-request/$10 reported caps stayed unchanged. No supervisor repair; worker failures above remain recorded. Reported pricing is not a hard billing guarantee. Normal container absence/scoped credential deletion/released JSON lease separately verified; no crash/overnight/security durability implication. Preparation passed **103 Python harness tests on Windows/Linux**, including seven-target and old/new-operation held-out regressions. Planning: 17 tasks / 19 scenarios, not executable coverage. Firmware/legacy/device reruns are not inferred.

## Sources, distinctions and limits

Official classic 4.0 guidebook **PDF 41 / printed 35, §3.2** supports grid/zoom-start playback; **PDF 165 / printed 159** supports current arranger scroll position; **PDF 171 / printed 165** discusses changed playback starts. These establish nonzero destinations, NOT this host clock/ownership/reset/head-only algorithm. Manual digest/provenance remains in `sources.md`; no new physical-gesture verification claimed.

P019's historical reference `02b83d51e693604458c4e49f7f2468117d43380e`, `src/Clip.cpp` **313–335**, derives repeat count by quotient and phase by remainder; `src/InstrumentClip.cpp` **361–403** also handles independent row positions. `src/NoteRow.cpp` **2407–2428** can attempt a late note start while resuming inside an existing gate. Thus this is deliberately **NOT historical full seek/resume parity**: no chase of prior finite tails, no immediate drone resume when its head precedes destination. These distinctions are policy-supplied source evidence, not a fresh worker inspection of unavailable historical excerpts or a verified exact official-release source claim. P004 seek releases, P008 history reset and P009 explicit quotient-based iteration are reversible fork choices.

No UI/rows/mutes, independent loops, reverse/pingpong, negative pre-roll, tempo/sample/media/automation seeking, arranger/session quantization, full chase, persistence, device/sink concurrency, allocation-free RT, bounded stop/reposition/publication or hardware timing claim. Host copies/proposals allocate. No ARM/QEMU/firmware/audio/device testing or instrumented coverage percentage; **hardware-unverified**. Native sanitizer evidence does not cover 32-bit sanitizers or alternate compilers. Worker test passes are not supervisor gates/review/integration acceptance.
