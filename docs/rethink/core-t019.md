# T019 — bounded native authored Clip codec v1

## Status and scope

**Independently accepted and integrated** exact candidate `833d5ba996ee23ea7cc089ec2b1a2b56dc71ae77`, run `20261011T053527Z-73130517`, batch `20261011T053527Z-a27e987e`. Trusted repaired-candidate fresh 64/32-bit gates each passed **149 tests / 99746 checks, isolated 6 / 1982, 9/9 targets**; all nine direct native sanitized binaries and 22 actual allocation reports /170failures passed. Read-only re-review accepted without findings. Worker-era status below remains historical, not current acceptance.

Worker implementation and narrow review repair complete for re-review; **supervisor owns repaired-candidate gates, review and integration**. Supplied `.agent-context/evidence.json` attributes a successful prior trusted `core-codec` gate to `353e66b4a79b253e8c601212b09ecaec022baf0f`; independent review requested the allocation-scope repair recorded below. Earlier worker evidence is retained as historical evidence, not execution by this repair worker. No commit, publication, flashing or protected-file changes performed. Base reported by `git rev-parse HEAD`: `33c317cb73a2de36f570c28d224fcc81ece701c5`; results below apply to that base plus the uncommitted T019 files, not an accepted candidate revision. No broad Git status/diff scans performed (supervisor owns those checks).

Normative source: complete readonly `.agent-context/codec-policy.md`, P021 (also `codec-contract.md`). CORE-021 is private native authored storage policy, **not official/community song import or historical source equivalence**. No new manual behavior inferred. Composition, performance and device ownership remain distinct.

## Trusted acceptance and retained revision

First candidate `353e66b4` passed gates but was NOT accepted: review caught framework CHECK assertions inside four armed failure scopes in NEW codec_allocation_test.cpp. Repair retained all sweeps, moved codec result capture alone inside scopes and all assertions after disarm. Repaired candidate was freshly gated in both ordinary ABIs and native sanitizers, then separately re-reviewed/accepted. Production codec unchanged by this repair; prior test/demo/observer sources unchanged.

Full logs: `.agent-runs/20261011T053527Z-73130517/attempt-1/gates/{stdout,stderr}.log`; both `attempt-{0,1}/review.json` receipts retained. Ordinary **9/9** and all nine direct native binaries: **149 / 99746 core, 6 /1982 allocation**, no ignored/filtered tests, 22reports/170actualfaults each. Actual enabled tool controls: clean0, UAF23, signed overflow1, leak23 with specific diagnostics; compile graph/flags/pin/linked runtimes passed. Re-review did not rerun commands and saw tail evidence only; parent inspected full log/controls independently. Worker table1974checks is earlier local evidence; repaired trusted final1982supersedes it for acceptance.

Exact original parent/head/policy digest, untouched prior sources, named container absence, scoped credential deletion and JSON lease release verified before checkpoint. Batch task-limit **1576.922seconds**, complete observed **61 requests /1,678,023tokens / reported $0.7932524**, includes original/repaired implementation/reviews; no fresh hidden budget. Campaign cumulative observed/reconciled reported spend **$1.4792152**. Not hard billing/supervising API coverage. Worker command/development failures below remain distinct from trusted execution; no storage/hardware durability inferred.

## Implementation and contracts

- `src/core/codec.{hpp,cpp}` depends only on composition. Explicit `CodecLimits{bytes,notes}` on both calls; zero is meaningful, no unlimited sentinel. `std::expected` owns complete bytes/Clip or typed `CodecError`, optionally carrying `ValidationError`.
- Wire header is exactly 18 bytes and each note exactly 21 bytes, per P021. Fixed-width little-endian shifts, `std::byte`, and fixed-width `std::bit_cast` for signed pitch; no packed structs, unsafe casts, native size/enum/variant serialization or borrowed output.
- Encoding checks note capacity, wire count/checked host length, then byte capacity before reserve/growth. Decoding checks actual byte capacity, header, magic/version, count cap, checked host length, expected byte capacity and exact framing before allocation or traversal. Arithmetic guard is division-before-multiplication, including on ELF32.
- Tags/unused payloads are canonical and rejected, never normalized. Scalar Note and final aggregate Clip factories retain their invariants; aggregate identity/order/values preserved. Bad records and bad compositions have distinct errors. Ordinary allocation exceptions propagate; no partial owned result and inputs unchanged.
- `tests/core/codec_test.cpp` appends seven tests, retaining every old source. Independent literal 102-byte golden covers mixed authored order, signed min/max/-1/zero, max ClipId/loop/duration, min/max velocity, finite/sustained articulation and all four condition alternatives. Additional max NoteId/onset and small iteration case; empty/exact/zero/one-below caps; all 102 proper byte prefixes; trailing/magic/version/count/ELF32 length rejection; canonical tags/arguments and factory errors, duplicate IDs/onsets and sustain collision; owned lifetime; every one-byte replacement (102 × 256) and 2,000 deterministic arbitrary spans. Valid mutations must re-encode to identical bytes and reproduce complete Clip equality. This is a finite corpus, not exhaustive parser coverage.
- `tests/core/codec_allocation_test.cpp` appends two isolated observed-ordinal sweeps (`encode-clip`, `decode-clip`). Meaningful owned four-note input, complete unchanged input, actual `bad_alloc` at every ordinal, no result, live-block balance, immediate same-input control-equivalent retry and M+1 sentinel output equality. Structural/count/byte encode/decode rejection also observes zero allocations. Existing observer and 20 fixtures are unchanged.
- `tests/core/codec_play.cpp` adds actual ninth CTest entry **CoreCodecPlay**: enter/history/undo/redo, bounded encoding, destruction of original source/history, owned decode, complete authored equality, destruction of stored bytes, corrupt/truncated/over-cap rejection without shell/player/ticket changes, actual bounded prepare/adopt, release and complete direct-original runtime/snapshot/ticket equivalence. Four literal expected events and two tickets asserted. This is an offline native storage simulation, not a filesystem transaction.
- Only existing two core CMake files have registration additions. Old source/test/demo/observer files were not edited. No legacy serializer or framework introduced.

## Worker environment and executed evidence

Linux `6.18.33.2-microsoft-standard-WSL2`, x86_64 GNU/Linux; Ubuntu GCC/libstdc++ 14.2.0 (`14.2.0-4ubuntu2~24.04.1`), CMake 3.28.3, Ninja 1.11.1, C++23 Debug; existing CppUTest pin `eccbc2190c672e598c1dd2bf5e4295f5ba27aad1`. Builds sequential, each `-j2`; outputs outside bind workspace in `/tmp/t019-{64,32,san}`. `readelf -h` confirmed ELF64 x86-64, ELF32 Intel 80386, native sanitized ELF64.

| Configuration | Worker results, final source | Exit |
|---|---|---|
| GCC14 Debug `-m64` | 9/9 CTest; CoreTests 149 tests / 99,746 checks; allocation 6 tests / 1,974 checks; seven actual demos | 0 |
| GCC14 Debug `-m32` | 9/9 CTest; same tests/checks; all demos | 0 |
| Native ASan/UBSan/LSan | all nine binaries directly executed; additionally 9/9 CTest; same tests/checks | 0 |
| Allocation report parsing | each configuration: 22 actual reports / 170 actual ordinal failures; new encode M=1, decode M=2; all positive/balanced/unchanged/sentinel | 0 |
| Native tool controls | clean exit 0; actual heap UAF, signed overflow, leak each exit 1 with matching diagnostics | expected |
| Instrumentation/runtime checks | all 28 authored core/test/demo/observer compilation entries carry sanitizer/frame-pointer flags; all nine executables link libasan/libubsan | 0 |

There are 510 actual allocation-failure throws across three configurations, **not** exhaustive owning inputs/branches. Previous 142 core tests and 4 allocation tests remain; no ignored/filtered tests in final full runs. The trusted supervisor gate is not claimed to have run.

### Exact build/test commands

Initial configure/build commands (each `&&` stage succeeded except the initial 64-bit build described below):

```sh
cmake -S tests/core -B /tmp/t019-64 -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_CXX_COMPILER=g++-14 -DCMAKE_C_COMPILER=gcc-14 -DCMAKE_CXX_FLAGS=-m64 -DCMAKE_C_FLAGS=-m64 > /tmp/t019-config64.log 2>&1
cmake --build /tmp/t019-64 -j2 > /tmp/t019-build64.log 2>&1
cmake -S tests/core -B /tmp/t019-32 -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_CXX_COMPILER=g++-14 -DCMAKE_C_COMPILER=gcc-14 -DCMAKE_CXX_FLAGS=-m32 -DCMAKE_C_FLAGS=-m32 -DFETCHCONTENT_SOURCE_DIR_CPPUTEST=/tmp/t019-64/_deps/cpputest-src > /tmp/t019-config32.log 2>&1
cmake --build /tmp/t019-32 -j2 > /tmp/t019-build32.log 2>&1
ctest --test-dir /tmp/t019-32 --output-on-failure > /tmp/t019-test32.log 2>&1
cmake -S tests/core -B /tmp/t019-san -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_CXX_COMPILER=g++-14 -DCMAKE_C_COMPILER=gcc-14 '-DCMAKE_CXX_FLAGS=-m64 -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie' '-DCMAKE_C_FLAGS=-m64 -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie' '-DCMAKE_EXE_LINKER_FLAGS=-fsanitize=address,undefined -no-pie' -DCMAKE_EXPORT_COMPILE_COMMANDS=ON -DFETCHCONTENT_SOURCE_DIR_CPPUTEST=/tmp/t019-64/_deps/cpputest-src > /tmp/t019-configsan.log 2>&1
cmake --build /tmp/t019-san -j2 > /tmp/t019-buildsan.log 2>&1
```

Final source rebuilds/runs (all exit 0):

```sh
for abi in 64 32; do
  cmake --build /tmp/t019-$abi -j2 > /tmp/t019-final-build$abi.log 2>&1 &&
  ctest --test-dir /tmp/t019-$abi --output-on-failure > /tmp/t019-final-test$abi.log 2>&1 &&
  /tmp/t019-$abi/CoreTests > /tmp/t019-final-core$abi.log 2>&1 &&
  /tmp/t019-$abi/CoreAllocationTests > /tmp/t019-final-alloc$abi.log 2>&1 || exit $?
done
cmake --build /tmp/t019-san -j2 > /tmp/t019-final-buildsan.log 2>&1 &&
for target in CoreTests CoreEditPlay CoreLiveEditPlay CoreBoundedPlay CoreHandoffPlay CoreAllocationTests CoreRepositionPlay CoreResumePlay CoreCodecPlay; do
  ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 /tmp/t019-san/$target > /tmp/t019-final-san-$target.log 2>&1 || exit $?
done
ctest --test-dir /tmp/t019-san -N
ctest --test-dir /tmp/t019-san --output-on-failure > /tmp/t019-final-testsan.log 2>&1
for abi in 64 32 san; do readelf -h /tmp/t019-$abi/CoreTests | grep -E 'Class:|Machine:'; done
/tmp/t019-64/CoreCodecPlay
```

Controls were compiled with Python `subprocess.run`, passing the following source on stdin to:
`g++-14 -x c++ - -o /tmp/t019-control -g -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie -no-pie` (exit 0).

```cpp
#include <cstdlib>
#include <climits>
#include <cstdio>
int main(int argc,char**) {
 if(argc==1) return 0;
 if(argc==2) { volatile int* p=new int(42); delete const_cast<int*>(p); return *p; }
 if(argc==3) { volatile int v=INT_MAX; return v+1; }
 void* p=malloc(123); std::printf("%p\n",p); return 0;
}
```

Executed `/tmp/t019-control` with zero/one/two/three `x` arguments, using `ASAN_OPTIONS=detect_leaks=1:halt_on_error=1`, `UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1`. Python asserted clean zero and each nonzero diagnostic (`heap-use-after-free`, `signed integer overflow`, `LeakSanitizer`); logs `/tmp/t019-control-{clean,uaf,overflow,leak}.log`. These intentionally defective controls are not product code.

Python then read only `/tmp/t019-san/compile_commands.json`, selected `/src/core/` and `/tests/core/` entries, asserted 28 entries and flags; `ldd /tmp/t019-san/<target>` for all nine, asserting libasan/libubsan; parsed the three final allocation logs for exactly 22 positive/equal-failure/unchanged/balanced/sentinel JSON reports. Corrected final check command exited 0. This is worker instrumentation verification, not the protected trusted gate.

### Development failures and repairs

1. Initial `cmake --build /tmp/t019-64 -j2` exit 1: attempted return of `expected<Clip,ValidationError>` as `expected<Clip,CodecError>`. Fixed by returning the successful owned Clip with `std::move(*clip)` after explicit error mapping. Rebuild exit 0.
2. First 64-bit CTest exit 8: golden fixture used nonzero onset with UINT32_MAX finite duration, violating Note's checked end arithmetic. This also caused allocation/golden assertions; no production codec fault established. Fixed golden and authored fixture to onset zero, changed outside-loop malformed test to a representable finite state, retained explicit finite-end overflow rejection. Subsequent 9/9 exit 0. No old acceptance assertion removed or weakened.
3. First instrumentation-report Python command exit 1 after successful tool controls: hand-counted 29 translation units, actual count 28. Corrected count; complete flags/runtime/report checks then exit 0.
4. Optional `file` inspection unavailable (`file: command not found`, shell continued); no install attempted. Used actual `readelf` ELF headers instead, exit 0.

## Limits and non-claims

Limits bound returned byte length and decoded note count; they do **not** bound all allocator footprint, quadratic authored aggregate validation, total CPU/wall time or allocation exceptions. Decode uses staged notes plus factory-owned copy. All tests are host allocating code; replacement-new live-block accounting does not cover arbitrary malloc/pools/bytes, and its malloc-backed observer limits allocation-family mismatch detection. Sanitizers cover native 64-bit only; 32-bit sanitizer/alternate compilers not run.

No CRC/authentication: corruption that yields another valid composition may validly decode. No full Project/song/preset format, official/community import, durable filesystem commit, physical storage/power-loss atomicity, editor/runtime persistence, concurrent sink rollback, allocation-free real-time, hardware/audio/timing or exhaustive parser coverage claim. Firmware not built/run and hardware-unverified. Supervisor owns protected gates, old-source preservation/diff verification, exact-candidate review and integration.

## Independent-review repair — allocation rejection scope

Repair base: `git rev-parse HEAD` returned `353e66b4a79b253e8c601212b09ecaec022baf0f` (exit 0). Results apply to that revision plus this uncommitted repair. Only `tests/core/codec_allocation_test.cpp` and this ledger were changed by this worker. No broad Git scans, commits, protected changes or supervisor gates performed.

All four preallocation probes now capture an owned expected result in an optional while `allocation_observer::Scope(1)` is armed. Assertions run after scope destruction: observer disarmed, typed NoteLimit/ByteLimit/LengthOverflow-or-Truncated rejection, zero observed allocations, no injected hit. The maximum-count header must yield LengthOverflow on 32-bit and Truncated on 64-bit. Existing encode/decode ordinal sweeps and all old source/test/demo/observer files are unchanged; no production codec change or test weakening.

Repair execution environment: Linux 6.18.33.2-microsoft-standard-WSL2 x86_64, glibc 2.39, Ubuntu GCC/libstdc++ 14.2.0-4ubuntu2~24.04.1. Fresh Ninja Debug builds outside the bind workspace, sequential `-j2`. Exact build/run commands:

```sh
cmake -S tests/core -B /tmp/t019-review-64 -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_CXX_COMPILER=g++-14 -DCMAKE_C_COMPILER=gcc-14 -DCMAKE_CXX_FLAGS=-m64 -DCMAKE_C_FLAGS=-m64 > /tmp/t019-review-config64.log 2>&1 && cmake --build /tmp/t019-review-64 -j2 > /tmp/t019-review-build64.log 2>&1 && ctest --test-dir /tmp/t019-review-64 --output-on-failure && /tmp/t019-review-64/CoreAllocationTests > /tmp/t019-review-alloc64.log 2>&1
cmake -S tests/core -B /tmp/t019-review-32 -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_CXX_COMPILER=g++-14 -DCMAKE_C_COMPILER=gcc-14 -DCMAKE_CXX_FLAGS=-m32 -DCMAKE_C_FLAGS=-m32 -DFETCHCONTENT_SOURCE_DIR_CPPUTEST=/tmp/t019-review-64/_deps/cpputest-src > /tmp/t019-review-config32.log 2>&1 && cmake --build /tmp/t019-review-32 -j2 > /tmp/t019-review-build32.log 2>&1 && ctest --test-dir /tmp/t019-review-32 --output-on-failure && /tmp/t019-review-32/CoreAllocationTests > /tmp/t019-review-alloc32.log 2>&1
cmake -S tests/core -B /tmp/t019-review-san -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_CXX_COMPILER=g++-14 -DCMAKE_C_COMPILER=gcc-14 '-DCMAKE_CXX_FLAGS=-m64 -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie' '-DCMAKE_C_FLAGS=-m64 -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie' '-DCMAKE_EXE_LINKER_FLAGS=-fsanitize=address,undefined -no-pie' -DFETCHCONTENT_SOURCE_DIR_CPPUTEST=/tmp/t019-review-64/_deps/cpputest-src > /tmp/t019-review-configsan.log 2>&1 && cmake --build /tmp/t019-review-san -j2 > /tmp/t019-review-buildsan.log 2>&1 && for target in CoreTests CoreEditPlay CoreLiveEditPlay CoreBoundedPlay CoreHandoffPlay CoreAllocationTests CoreRepositionPlay CoreResumePlay CoreCodecPlay; do ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 /tmp/t019-review-san/$target > /tmp/t019-review-san-$target.log 2>&1 || exit $?; done && ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 ctest --test-dir /tmp/t019-review-san --output-on-failure
```

All three commands exited 0: 9/9 CTest targets each ABI and native sanitizer configuration; all nine native sanitized binaries also ran directly, exit 0. Native sanitized CoreTests: 149 tests / 99,746 checks. CoreAllocationTests each configuration: 6 tests / **1,982 checks** (eight new checks), zero ignored/filtered. No repair development failures occurred.

Executed `python3` report verification (exit 0): parsed `ALLOCATION_SWEEP` JSON from `/tmp/t019-review-alloc64.log`, `/tmp/t019-review-alloc32.log`, `/tmp/t019-review-san-CoreAllocationTests.log`; asserted exactly 22 reports each, positive allocations equal actual failures, unchanged/balanced/sentinel all true, and encode-clip M=1 / decode-clip M=2. Each configuration reported 170 actual ordinal faults (510 total). This is actual report evidence, not exhaustive failure coverage.

Sanitizer positive controls and instrumentation/runtime inspection were **not repeated by this repair worker**; prior trusted gate evidence is attributed to the supervisor, not claimed as new independent execution. Supervisor owns repaired-candidate gate/review/diff/integration. Firmware, physical durability, official import, exhaustive parsing, RT and hardware/audio remain unverified; all earlier limits remain in force.
