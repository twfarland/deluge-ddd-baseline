# T020 — explicit rational sample clock (worker evidence)

## Current independent acceptance

**Accepted/integrated** exact `1eb9e0c3834af0df1e87f7a52f93145b8f5c8550`, run `20261011T061510Z-2145d84f`, first child of batch `20261011T061510Z-3660c5de`, exact base `0eb54f6a7dc14495794893a313661da22e24c4ad`. Fresh trusted ordinary64/32 gates each passed **156 core tests /109983 checks, isolated7 /2010,10/10targets**; all ten direct native ASan/UBSan/LSan binaries passed,23reports/171actualfaults per configuration. Actual clean/UAF/overflow/leak controls and compile source/flags/runtime checks passed. Read-only review accepted without findings, did not rerun tests and saw only tail control evidence; parent inspected full raw log. Original nine-target/22-case sources unchanged. Root verified exact original parent/ancestor/policy digest and all campaign named container/scoped-copy/lease absence. Logs/receipt: `.agent-runs/20261011T061510Z-2145d84f/attempt-0/{gates/stdout.log,review.json}`.

T020 observed settled usage **32requests /961423tokens /reported$0.4533788**. Its exact accepted head was the successor's original base, not inferred promotion. Batch2674.125seconds stopped at two-task limit after T021 exhausted its repair and source review still required revision; T021 was NOT integrated. Batch complete usage78requests/2,374,511tokens/$1.1104172 includes both children, not T020 alone. Worker-era pending wording below is preserved as historical stage evidence, superseded only by independently recorded results above. Host mapping is not audio/RT/device proof.

## Status and scope

Implemented ONLY P022 / CORE-022 from the complete readonly
`.agent-context/sample-clock-policy.md` and [sample-clock-contract.md](sample-clock-contract.md).
Worker validation passed below. **Trusted gates, sanitizer controls/flag audit,
read-only review and integration remain supervisor-owned and pending.** No commit,
publish, flash, protected-file edit or broad Git status/diff/check scan was performed.
Base revision obtained by `git rev-parse HEAD` (exit 0):
`0eb54f6a7dc14495794893a313661da22e24c4ad`; evidence describes that base plus
uncommitted T020 changes, not a committed or independently accepted candidate.

Authored changes are confined to `src/core/`, `tests/core/`, and this ledger.
All old source/test/demo/observer files were left untouched; only the two core
CMake lists were extended to compile new sources and register the tenth target.
Supervisor owns independent Git/diff verification. All nine old targets and their
22 allocation reports remain mandatory, alongside the new target/report.

## Contract and implementation

- `src/core/sample_clock.{hpp,cpp}` provides distinct checked `SampleFrame`
  (uint64, including zero/MAX), `SampleRate` (uint32, 8000–192000), `BPM`
  (uint16, 1–999), and `TicksPerQuarter` (uint16, 1–960). Factories reuse the
  original-integer `BoundaryInteger` convention, rejecting narrowing/range errors.
- `SampleClock` is an explicit owned value with rate, BPM, TPQ, physical tick
  origin and sample origin. `map(AbsoluteTick)` returns expected frame or typed
  `BeforeOrigin`/`TimeOverflow`; it has no transport/player/device discovery.
- For delta >= 0, numerator = rate*60, denominator = BPM*TPQ, delta = q*d+r.
  The exact increment is q*n + floor(r*n/d). Here d <= 959040 and n <= 11520000,
  so r*n fits uint64. Check q against remaining sample capacity/n, then check
  the fractional addition. Overflow of the naive delta*n does not reject a
  representable final result. Zero delta maps MAX origin exactly. No float,
  compiler-only extended integer or per-tick accumulation is used.
- `mapSampleEvents(clock, immutable span, size_t eventLimit)` returns an owned
  `vector<SampleEvent>` or `SampleClockError`. EventLimit precedes any allocation
  or traversal. Zero accepts empty input. After reserve, validate each event in
  input order: nondecreasing ticks, legal kind, On onset==tick, Off onset<=tick;
  malformed events return `InvalidEvent`, then valid events undergo clock mapping.
  No partial output is exposed. Allocation exceptions propagate without input
  mutation. Beyond the specified EventLimit precedence, validation/conversion
  precedence is input order (documented reversible implementation choice).
- Exact ordering, full activation/note/physical onset/optional musical occurrence,
  pitch and velocity are copied. No Off-first resort is done when different
  physical ticks collide on a sample frame. Runtime clock is not authored Clip
  data and is not serialized.

## New executable evidence

`tests/core/sample_clock_test.cpp` adds seven tests: supported/rejected integer
boundaries and compile-time type/input separation; literal fractional/nonzero
anchors; MAX and final overflow; representable `floor(MAX*500/999)` despite naive
product overflow; long-run exact mapping and 10000 independently reduced-rational
comparisons; zero/exact/insufficient limits and malformed kind/order/identity;
clock conversion errors and complete valid input/clock preservation and retry;
owned source destruction, collisions and full ordinary/resumed metadata; actual
Always resumption; and every split 0..25 of a real normal bounded schedule versus
whole output, complete player state, authored snapshot and ticket consumption.
Numeric literals were calculated independently using Python integer arithmetic,
not the production mapping helper. This is deterministic host policy coverage,
not historical or musical-audio equivalence.

`tests/core/sample_clock_play.cpp` is actual **CoreSampleClockPlay**, the tenth
CTest entry. A finite probabilistic note and drone are natively encoded and
compared to an independent literal 60-byte wire golden, decoded into composition,
then actually prepared/adopted with bounded playback. An insufficient sample
limit refuses without changing complete current state/snapshot, batch, clock,
tickets or script offset; the same batch retries successfully before shell
adoption. Direct bounded playback provides full player/trace/ticket equivalence.
Actual stop releases are mapped too. Independent complete literal physical and
sample event traces assert frames **100,100,502,3318**, full identities including
null ordinary occurrence, pitch/velocity and two consumed tickets. Complete final
player/snapshot/clock/ticket equality is checked. This is not a canned event echo.

`tests/core/sample_clock_allocation_test.cpp` is a new isolated source linked only
into CoreAllocationTests. **map-events** measures positive M=1 on the selected
four-event owning fixture with ordinary/resumed metadata and quantization
collisions. The real ordinal throws bad_alloc, leaves no result, balances live
replacement-new blocks, compares complete immutable event inputs and clock, and
immediately retries to both full control and independent literal output equality.
M+1 succeeds equivalently. EventLimit under an armed first failure observes zero
allocations. Old observer and all old allocation sources/reports are unchanged.
Each configuration produced **23 reports / 171 actual ordinal failures**, including
170 old and one new failure; across three configurations, 513 selected failures.
These are not exhaustive allocation/input/branch/concurrency/OS-exhaustion claims.

## Environment and commands actually executed

Linux WSL2 `6.18.33.2-microsoft-standard-WSL2`, x86_64 GNU/Linux;
Ubuntu GCC/libstdc++ 14.2.0 (`14.2.0-4ubuntu2~24.04.1`), CMake 3.28.3,
Ninja 1.11.1; C++23, Debug. CppUTest remains pinned at
`eccbc2190c672e598c1dd2bf5e4295f5ba27aad1`. Configurations were built sequentially
with Ninja **-j2**, not concurrently. Build/test outputs stayed under `/tmp`.

Initial development commands:

```sh
cmake -S tests/core -B /tmp/t020-native -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_C_COMPILER=gcc-14 -DCMAKE_CXX_COMPILER=g++-14 -DCMAKE_C_FLAGS=-m64 -DCMAKE_CXX_FLAGS=-m64 > /tmp/t020-native-configure.log 2>&1
cmake --build /tmp/t020-native -j2 > /tmp/t020-native-build.log 2>&1
```

Configure exit 0; initial build exit 1: new test CHECK macro passed explicit-bool
`std::expected` to CppUTest's bool parameter. Fixed ONLY the new test source by
using the established `CHECK_TRUE` wrapper convention. No acceptance/test was
removed. A preliminary independent-golden helper invocation used unavailable
`python` (exit 127; its compound shell ended exit 2 due to nonexistent build glob);
rerun with `python3` successfully printed independent integer oracles (exit 0).

Final native commands (each exit 0):

```sh
cmake --build /tmp/t020-native -j2 > /tmp/t020-native-build-retry.log 2>&1
ctest --test-dir /tmp/t020-native --output-on-failure > /tmp/t020-native-ctest.log 2>&1
/tmp/t020-native/CoreTests -g SampleClockTests -v > /tmp/t020-native-focused.log 2>&1
/tmp/t020-native/CoreAllocationTests -v > /tmp/t020-native-allocation.log 2>&1
/tmp/t020-native/CoreTests > /tmp/t020-native-core.log 2>&1
```

32-bit commands (each exit 0):

```sh
cmake -S tests/core -B /tmp/t020-32 -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_C_COMPILER=gcc-14 -DCMAKE_CXX_COMPILER=g++-14 -DCMAKE_C_FLAGS=-m32 -DCMAKE_CXX_FLAGS=-m32 -DFETCHCONTENT_SOURCE_DIR_CPPUTEST=/tmp/t020-native/_deps/cpputest-src > /tmp/t020-32-configure.log 2>&1
cmake --build /tmp/t020-32 -j2 > /tmp/t020-32-build.log 2>&1
ctest --test-dir /tmp/t020-32 --output-on-failure > /tmp/t020-32-ctest.log 2>&1
/tmp/t020-32/CoreTests > /tmp/t020-32-core.log 2>&1
/tmp/t020-32/CoreAllocationTests -v > /tmp/t020-32-allocation.log 2>&1
```

Native sanitized configure/build and direct binary loop (each exit 0):

```sh
cmake -S tests/core -B /tmp/t020-san -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_C_COMPILER=gcc-14 -DCMAKE_CXX_COMPILER=g++-14 '-DCMAKE_C_FLAGS=-m64 -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie' '-DCMAKE_CXX_FLAGS=-m64 -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie' '-DCMAKE_EXE_LINKER_FLAGS=-fsanitize=address,undefined -no-pie' -DFETCHCONTENT_SOURCE_DIR_CPPUTEST=/tmp/t020-native/_deps/cpputest-src > /tmp/t020-san-configure.log 2>&1
cmake --build /tmp/t020-san -j2 > /tmp/t020-san-build.log 2>&1
for target in CoreTests CoreAllocationTests CoreEditPlay CoreLiveEditPlay CoreBoundedPlay CoreHandoffPlay CoreRepositionPlay CoreResumePlay CoreCodecPlay CoreSampleClockPlay; do
  ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 /tmp/t020-san/$target > /tmp/t020-san-$target.log 2>&1 || exit $?
done
```

| Worker configuration | Result | CoreTests | Isolated allocation | Targets / reports |
|---|---|---|---|---|
| Native -m64 Debug | PASS | 156 / 109983 checks | 7 / 2010 checks | 10/10 CTest; 23 reports / 171 faults |
| -m32 Debug | PASS | 156 / 109983 checks | 7 / 2010 checks | 10/10 CTest; 23 reports / 171 faults |
| Native ASan/UBSan/LSan flags | PASS direct executions, no diagnostics | 156 / 109983 checks | 7 / 2010 checks | 10/10 direct binaries; 23 reports / 171 faults |

Focused native new group: 7 ran / 10237 checks, 149 intentionally filtered;
full runs: zero filtered/ignored. Reports were parsed with `python3` from actual
worker logs, counting 23 and summing 171 in each configuration, explicitly checking
the map-events record (M=failures=1, unchanged/balanced/sentinel=true).
This table does NOT claim the supervisor's trusted sanitizer activation controls,
compile-command/flag/runtime audit, or acceptance ran. Those remain mandatory.

## Honest limitations / handoff

- Trusted `core-sample-clock` gates (fresh two ABIs/all ten direct native sanitized
  targets, actual sanitizer controls/compile/flag/runtime validation and 23 reports),
  independent review, Git checks and integration: **pending**, supervisor-owned.
- Planning gates and legacy firmware builds: not run by this worker; not substitutes
  for the task tests. 32-bit sanitizers, other compilers and instrumentation coverage
  percentages: not run. Logs are ephemeral `/tmp` worker artifacts, not trusted
  supervisor evidence.
- This is an allocating host mapping boundary with a finite event count, not a
  bound on total allocations/CPU/latency, an allocation-free callback, sink rollback,
  concurrent exactly-once adoption or measured real-time readiness. Replacement-new
  live counts are blocks, not arbitrary malloc/pools/bytes; the existing malloc-backed
  observer's allocation-family checking limitation still applies.
- No tempo engine/modulation, swing, external synchronization, voice oscillator,
  device time discovery, media phase, UI/global/services discovery or firmware adapter
  was added. No historical-source, audible, hardware or RT parity is asserted.
  **Hardware-unverified; no flashing.**
