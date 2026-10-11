# T018 — bounded Always late-note resumption

Status: **independently accepted and integrated** at exact candidate `bf7f046e8fee5e7677db2deeb9f49d2791cf2ce5`, fresh run `20261011T050828Z-1d695ef0`. Trusted fresh 64/32-bit gates passed **8/8 targets, 142 core tests / 7471 checks, isolated 4 / 1910**; all eight direct native sanitized binaries passed, 20 reports / 167 failures per configuration. Read-only review accepted without findings. Worker base-era evidence below remains distinct: base `d8a01713d4981adb8eb14f501130b40f0bc0a077` plus then-uncommitted outputs; worker did not commit/publish/flash. Supervisor created and exact-fast-forwarded the validated candidate. Earlier timeout/explicit audited fresh-budget retry are recorded below.

## Timeout, accounting reconciliation and trusted acceptance

First run `20261011T042411Z-f183b876`, batch `20261011T042411Z-0930ef29`, blocked during a broad bind-mount Git tool call: role deadline 1800 seconds, returned after cleanup at 2320.312 seconds; batch 2346.641 seconds. No candidate/gates/review/acceptance. Original receipt remains `usage-incomplete`: 25 observed requests / 698,697 tokens / $0.2397604 reported, unfinished agent session, verified cleanup. Parent did not automatically resume that budget or mark the session settled.

Explicit zero-model operator audit found 25 turn starts, 25 complete assistant responses with unique IDs/full priced usage/raw completed reasons, 34 started versus 33 completed local tools, and last event inside the Git tool after the final priced response. Inspected Pi1.0 sequential agent loop awaits model response then tool execution before another turn. No subsequent turn/compaction event; container absence confirmed. Thus completed provider-response usage was reconciled for a NEW dispatch, not successful session/candidate acceptance. Audit: original run's `operator-accounting-audit.json`. Original receipt/workspace were preserved; a separate unaccepted operator source seed `20261011T050822Z-e4457fba` (`e71fa68a`) copied only six changed task files into a clean clone. Native supervisor Git inspection replaced worker broad scans; protected prompt repair `d8a01713` passed 105 harness tests.

Fresh explicit `run --task T018 --retry-blocked --seed-run 20261011T050822Z-e4457fba` used 1200-second roles/900-second gates/60 requests/3-million tokens and remaining reported campaign budget $99.7602396. It completed settled implementation/review: **36 requests / 1,197,934 tokens / reported $0.4462024**. Implementation 665.031 seconds; trusted gates 370.203 seconds. First attempt accepted without findings/repair. Campaign observed/reconciled spend after both invocations: **$0.6859628**, not actual provider billing or supervising API costs.

Mounted `/trusted/gates.py core-resumption --root /workspace` at exact candidate `bf7f046e8fee5e7677db2deeb9f49d2791cf2ce5` exited 0. Fresh ordinary GCC14 Debug 64/32-bit configure/build/verbose CTest, boundary/source graph/pin checks and all eight registrations passed. Each ABI retained old sources and ran **142 / 7471 core, isolated 4 / 1910, six real demos, 8/8 targets**, no ignored/filtered tests; all 20 positive reports total **167 actual ordinal failures**. Native ASan/UBSan/LSan compile flags/source graph/runtime validation and all eight direct binaries passed, same checks/reports, leak detection enabled. Actual trusted controls: clean 0, UAF 23, signed overflow 1, leak 23 with specific diagnostics. Full logs: fresh run `attempt-0/gates/{stdout,stderr}.log`.

Read-only review inspected complete P020, production/test/demo/fault implementation and trusted gate logic; accepted without findings. It did not rerun tests and saw only tail sanitizer evidence, not earlier ordinary/control/configuration raw output; parent independently inspected full log. Review receipt: `attempt-0/review.json`. Parent verified original base/head/protected digest, all prior test/demo/observer sources unchanged, then exact fast-forward; cleanup separately verified. No acceptance inferred from failed/worker-only evidence.

## Contract and implementation

Readonly `.agent-context/resumption-policy.md` was read completely. [P020](resumption-contract.md) is the governing protected policy; no changes to that contract or P015–P019 are proposed. Historical `02b83d51` NoteRow late-start evidence cited there motivates investigation, not exact official-release provenance/parity. Official drone intent remains OFFICIAL-OLED-4.1 / classic 4.0 PDF 54, printed 48 (CORE-004); resumption identities, limits and conditional rejection are explicit fork choices.

T018 API/implementation and new source registrations were already present when this worker session began. This session inspected them, added two focused tests and public API comments, executed development validation and completed this ledger. No old test, demo or observer source was edited. No broad Git status/diff/check was run; supervisor owns preservation/diff verification.

Task files:

- `src/core/performance.hpp`: functional `resumeClip`, finite `ResumeLimits`, typed `ResumeError`, owned `ResumedClip`; appended optional checked `EventIdentity::musicalOccurrence`, default null.
- `src/core/performance.cpp`: existing `repositionClip` supplies fresh mapped runtime and complete old releases. Resume prechecks the old release count before that helper. Head-only P019 API/behavior remains separate and unchanged. Identity ordering extends note/physical onset by null-before-present musical occurrence.
- `tests/core/resume_test.cpp`: nine new tests, in the existing CoreTests target via append-only source registration.
- `tests/core/resume_allocation_test.cpp`: one new isolated observer sweep; existing observer and 19 fixtures unchanged.
- `tests/core/resume_play.cpp`: actual eighth CTest executable, CoreResumePlay.
- `tests/core/CMakeLists.txt`: new test/fault source registrations and executable only.

For a finite gate, candidate heads are obtained directly from the inclusive interval `[max(0,D-duration+1),D-1]`, intersected with `onset+k*loopLength`, `k>=0`, using quotient/remainder ceil and floor. No elapsed-loop traversal or unlimited generation/postfilter occurs. Authored notes are processed in pitch/NoteId order, eligible occurrences ascending. Each candidate checks occurrence capacity before increment/processing, then condition, release arithmetic, event capacity and sounding capacity before growth. A sustained onset-zero Always note resumes once at musical occurrence zero when D>0 and suppresses its future head.

All old complete Off identities/pitch/velocity precede resumed Ons. Resumed identity contains new activation, physical onset at the command cursor and actual checked past musical head. Remaining deadline arithmetic checks both physical and musical horizons. Ordinary scheduled events continue to use null occurrence metadata, including future heads after resumption. Stored promises survive compatible property publication; removal/pitch/kind releases use exact complete identities. State equality used by prepared adoption already includes full identities, so occurrence differences invalidate plans without a parallel guard mechanism.

Eligible conditional past candidates reject atomically with UnsupportedCondition; no tickets/history/RNG decisions are invented. Future conditional heads remain ordinary explicit-ticket scheduling. Errors and allocation exceptions leave input runtime/composition untouched; outputs and replacement state are private proposals.

## Focused evidence

The nine Resume tests cover:

- D=0, head/end/tail boundaries; active/stopped and repeated same-cursor replacement.
- Multiple overlapping finite occurrences and drone, unique identities, exact physical deadlines and exact future Off pairing.
- Huge destination with direct enumeration; a legal UINT32_MAX-duration gate with occurrence cap 1 rejects incrementally rather than traversing/materializing its enormous candidate range. Onset zero plus UINT32_MAX duration is valid checked composition arithmetic.
- Zero/exact/one-below capacities, ties and precedence, old-release precheck, initial mapped physical overflow, physical/musical remaining overflow and immutable error inputs.
- Conditional tail rejection, rejection after privately staged Always candidates, legal head-at-destination ticket evaluation and ordinary null identities.
- Owned proposal lifetime after input destruction, deliberately unsorted authored lanes/IDs, complete ordered On trace, release-before-natural-On at a shared tick and repeated stop.
- All 26 two-way partitions of future `[0,25)` against unbounded trace/final state, using bounded first windows and actual preparation/adoption second windows.
- Publication retained deadlines/removal, restart and head-only reposition release identities.
- Prepared runtime guard discrimination through two legal resumed/publication histories whose sole runtime difference is occurrence metadata.

CoreResumePlay actually starts old voices, resumes two overlapping finite occurrences plus drone, materializes batch/replacement before offer, refuses a five-event old-Off/resumed-On batch with only four slots, verifies unchanged shell/current/script, then retries the same batch and performs a statically nonthrowing unique_ptr ownership swap. It prepares/adopts future bounded scheduling and materializes stop before offering. It asserts a declared 12-event complete identity/pitch/velocity trace, resumed/future/stopped runtime including anchor/history/heads, deadlines and zero consumed tickets. This proves that particular fixed-slot shell transaction, not arbitrary sink rollback or concurrent ownership.

The isolated resume fixture starts with nonzero musical anchor 12, physical cursor 5, existing sounding ownership, pending heads and condition history. Destination 26 is outside the past conditional gate, allowing successful Always resumption. Each observed ordinal throws bad_alloc, yields no result, balances replacement-new live blocks and preserves complete player/snapshot/authored/ticket/offset inputs. Immediate same-input retry and M+1 sentinel match full control output/runtime. Resume M=14; all 14 failures were actually injected per configuration.

## Worker environment and actual commands

Linux x86_64 container, GCC/G++ 14.2.0 (Ubuntu `14.2.0-4ubuntu2~24.04.1`), C++23 Debug, CMake with Ninja; workspace is a host bind mount. CppUTest remains the existing pinned FetchContent revision `eccbc2190c672e598c1dd2bf5e4295f5ba27aad1`. Builds/logs are under `/tmp`, not repository outputs. Native compiler default is 64-bit; separate build uses `-m32` on C and C++. These are development results, not the protected trusted gate.

Initial command (exit 1, configure failed; build/test not run):

```sh
cmake -S tests/core -B /tmp/t018-64 -DCMAKE_CXX_COMPILER=g++-14 -DCMAKE_C_COMPILER=gcc-14 -DCMAKE_BUILD_TYPE=Debug > /tmp/t018-config64.log 2>&1 && cmake --build /tmp/t018-64 -j4 > /tmp/t018-build64.log 2>&1 && ctest --test-dir /tmp/t018-64 --output-on-failure > /tmp/t018-test64.log 2>&1
```

Unix Makefiles could not configure because make is unavailable. Reversible resolution: select the installed Ninja generator; no installation or service changes.

Executed configure/build commands (each chain exit 0):

```sh
cmake -G Ninja -S tests/core -B /tmp/t018-native -DCMAKE_CXX_COMPILER=g++-14 -DCMAKE_C_COMPILER=gcc-14 -DCMAKE_BUILD_TYPE=Debug > /tmp/t018-config-native.log 2>&1 && cmake --build /tmp/t018-native -j4 > /tmp/t018-build-native.log 2>&1 && ctest --test-dir /tmp/t018-native --output-on-failure > /tmp/t018-test-native.log 2>&1

cmake -G Ninja -S tests/core -B /tmp/t018-32 -DCMAKE_CXX_COMPILER=g++-14 -DCMAKE_C_COMPILER=gcc-14 -DCMAKE_BUILD_TYPE=Debug -DCMAKE_C_FLAGS=-m32 -DCMAKE_CXX_FLAGS=-m32 -DFETCHCONTENT_SOURCE_DIR_CPPUTEST=/tmp/t018-native/_deps/cpputest-src > /tmp/t018-config32.log 2>&1 && cmake --build /tmp/t018-32 -j4 > /tmp/t018-build32.log 2>&1 && ctest --test-dir /tmp/t018-32 --output-on-failure > /tmp/t018-test32.log 2>&1

cmake -G Ninja -S tests/core -B /tmp/t018-san -DCMAKE_CXX_COMPILER=g++-14 -DCMAKE_C_COMPILER=gcc-14 -DCMAKE_BUILD_TYPE=Debug '-DCMAKE_C_FLAGS=-fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie' '-DCMAKE_CXX_FLAGS=-fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie' '-DCMAKE_EXE_LINKER_FLAGS=-fsanitize=address,undefined -no-pie' -DFETCHCONTENT_SOURCE_DIR_CPPUTEST=/tmp/t018-native/_deps/cpputest-src > /tmp/t018-config-san.log 2>&1 && cmake --build /tmp/t018-san -j4 > /tmp/t018-build-san.log 2>&1
```

After adding the two focused tests, executed (exit 0 each):

```sh
cmake --build /tmp/t018-native -j4 > /tmp/t018-build-native-final.log 2>&1 && ctest --test-dir /tmp/t018-native --output-on-failure > /tmp/t018-test-native-final.log 2>&1 && /tmp/t018-native/CoreTests > /tmp/t018-count-native.log && /tmp/t018-native/CoreAllocationTests > /tmp/t018-alloc-native.log
cmake --build /tmp/t018-32 -j4 > /tmp/t018-build32-final.log 2>&1 && ctest --test-dir /tmp/t018-32 --output-on-failure > /tmp/t018-test32-final.log 2>&1 && /tmp/t018-32/CoreTests > /tmp/t018-count32.log && /tmp/t018-32/CoreAllocationTests > /tmp/t018-alloc32.log
cmake --build /tmp/t018-san -j4 > /tmp/t018-build-san-final.log 2>&1 && for t in CoreTests CoreAllocationTests CoreEditPlay CoreLiveEditPlay CoreBoundedPlay CoreHandoffPlay CoreRepositionPlay CoreResumePlay; do ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 /tmp/t018-san/$t > /tmp/t018-san-$t.log 2>&1 || exit $?; done
```

After comment-only public-header clarification, concurrent `-j4` rebuilds of the same three configurations were attempted with 100-second tool timeouts. All three timed out during compilation; no completed build/test result is claimed for those attempts. Native/32 commands were their build+CTest chains above without standalone count invocations; sanitizer command was the same build+direct-binary loop. Their `*-build-*-final.log` files were overwritten by these interrupted attempts. Process inspection showed no remaining T018 compiler/build children. Cause was not proven; no product/test assertion failure was observed. Bounded sequential `-j2` retries then completed (exit 0 each):

```sh
cmake --build /tmp/t018-native -j2 > /tmp/t018-build-native-retry.log 2>&1 && ctest --test-dir /tmp/t018-native --output-on-failure > /tmp/t018-test-native-retry.log 2>&1
cmake --build /tmp/t018-32 -j2 > /tmp/t018-build32-retry.log 2>&1 && ctest --test-dir /tmp/t018-32 --output-on-failure > /tmp/t018-test32-retry.log 2>&1
cmake --build /tmp/t018-san -j2 > /tmp/t018-build-san-retry.log 2>&1 && for t in CoreTests CoreAllocationTests CoreEditPlay CoreLiveEditPlay CoreBoundedPlay CoreHandoffPlay CoreRepositionPlay CoreResumePlay; do ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 /tmp/t018-san/$t > /tmp/t018-san-$t.log 2>&1 || exit $?; done
```

## Actual results and allocation reports

| Development configuration | CoreTests | CoreAllocationTests | Executable coverage | Status |
|---|---:|---:|---|---|
| ordinary native 64-bit | 142 tests / 7471 checks | 4 tests / 1910 checks | all eight CTest entries, 8/8 | pass |
| ordinary 32-bit | 142 / 7471 | 4 / 1910 | all eight CTest entries, 8/8 | pass |
| native ASan/UBSan with leak detection requested | 142 / 7471 | 4 / 1910 | all eight binaries directly executed | pass, no reported diagnostics |

No ignored/filtered tests. Existing 133 core tests remain; nine new Resume tests account for the increase. All six demos passed, including CoreResumePlay's 12-event trace. Native direct sanitizer execution is not a 32-bit sanitizer result. No quantitative instrumentation coverage percentage is claimed.

Each of the three configurations emitted **20 actual ALLOCATION_SWEEP reports**, each with unchanged/balanced/sentinel true. Counts (allocations = injected failures):

| Operation | Per configuration |
|---|---:|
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
| reposition | 6 |
| resume | 14 |
| **Total** | **167** |

Thus this corpus executed 501 observed-ordinal failures across the three configurations, including 42 resume failures; repeated later execution is not double-counted. Original 19 operation reports retain their prior counts (153 total per configuration).

## Supervisor evidence and limitations

- Trusted `core-resumption` gates: **pending/not run by this worker**. Supervisor must independently verify fresh eight-target ordinary two-ABI builds, all eight direct native sanitizer binaries, actual compiler/ABI/flag/runtime controls and all 20 operation reports. Worker did not run UAF/overflow/leak negative controls or independent compile-command/runtime activation checks; requested sanitizer flags and clean executions alone do not replace them.
- Independent review and integration: **pending**. Supervisor owns Git preservation/diff checks and accepted revision. Protected harness/queue/contracts were not edited in this session; no planning/harness scans were performed.
- This is allocating, forward Always gate/drone resumption. Authored-size sorting/copies and inspection of old ownership remain outside capacity CPU/memory/RT bounds. Allocation exceptions propagate rather than becoming capacity errors.
- No conditional-history reconstruction, sample/oscillator phase chase, reverse/pingpong, independent rows, arranger launches/automation, media/device realization or full seek parity.
- Selected observer ordinals are not exhaustive allocation-family/input/branch/concurrency/OS-exhaustion coverage. Existing malloc-backed observer limits allocation-family mismatch proof; live-block balance is not bytes or arbitrary pool/malloc coverage.
- No arbitrary sink rollback, concurrent/one-shot adoption, allocation-free RT, firmware build, timing measurement, audio/MIDI/CV behavior or physical-device equivalence. Hardware **not run / hardware-unverified**.
