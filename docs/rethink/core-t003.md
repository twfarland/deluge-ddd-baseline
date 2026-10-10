# T003 — first portable authored composition slice

Status: independently accepted and integrated at `2e9e8e89698829923840f2b11d6d0f816983b4dd` in run `20261010T063310Z-72a62c33`. Worker evidence below remains distinct from supervisor evidence.

## Supervisor acceptance and follow-up

Trusted gates rebuilt the isolated target using GCC 14.2.0/C++23 Debug in both `-m64` and `-m32`; each ran 21 tests / 403 checks, with no ignored/filtered tests. Include/global and compile-source checks passed. Independent read-only review accepted the exact candidate after requiring correction of the overly broad integer-input constraint: character types accepted by `std::integral` are not all supported by `std::in_range`. The corrected factory constraint has compile-time API rejection checks and signed/unsigned-byte boundary tests.

The reviewer also suggested protecting deleted rvalue `Clip::notes()` access with requires-expression tests. These were added as a test-only follow-up: both mutable and const temporary owners must fail to expose a borrowed span; both lvalue forms remain valid. This follow-up is separate from the exact independently reviewed source revision. Full trusted `core-model` gates passed again at `1e590f2a` using the bootstrap Docker image: fresh 64-bit and 32-bit builds each ran 21 tests / 403 checks, plus the new compile-time lifetime assertions, boundary and compile-source checks (exit 0). Logs are retained under `.agent-runs/bootstrap/core-lifetime-followup/`. No production source change was made in the follow-up. Playback, firmware, RT suitability and hardware remain unverified.
Scope profile: `official-core-4x`. Base revision: `f8d0e3ccb6bd3cccc16feaa763b7f275a167c255` plus the uncommitted T003 files listed below. No candidate commit was created by this worker. Test results refer to that working-tree implementation, not to a committed/reviewed candidate or firmware.

## Targets and ownership

- `src/core/CMakeLists.txt`: independent C++23 static library `deluge_core`, compiling only `composition.cpp`, with only its own public include directory. No legacy build wiring, target dependencies or globals.
- `src/core/composition.hpp` / `.cpp`: checked values, authored pitched Note, authored pitched Clip, explicit articulation and condition alternatives.
- `tests/core/CMakeLists.txt`: standalone project; directly fetches the existing CppUTest pin `eccbc2190c672e598c1dd2bf5e4295f5ba27aad1` from `https://github.com/cpputest/cpputest.git`. CTest executable/entry is `CoreTests`; no CppSpec or third test framework is added. CppUTest self-tests are disabled, not core acceptance tests. CppUTest's allocation macro instrumentation is disabled to avoid standard-header rewriting; this is not memory-leak coverage.
- `tests/core/composition_test.cpp`: 21 deterministic value-model tests plus compile-time API checks (20 before the input-contract repair below).

Construction takes explicit values only. Core headers are approved standard headers or core-owned headers. No scheduler, editor commands, captured editor scope, probability evaluation, transport, performance history, iteration counters, voices, media, device realization, persistence or RNG is implemented. A condition's authored N/M is not a runtime iteration counter. Cross-screen intervals remain editor metadata per P006 and do not enter these authored values.

## A009 — reversible initial pitched-clip invariants

Context: T003 needs real owned, validated authored data before editing/performance targets. Official text does not settle every collision or internal storage rule. These are explicit fork choices, not claims about verified official source behavior. This slice models chromatic pitched notes only; kit/drum targets and independent row lengths remain future composition work.

1. `TickPosition` is unsigned 32-bit, including zero; `TickDuration` is positive unsigned 32-bit. Loop length uses a checked duration, so zero/negative loops cannot be supplied. One tick is an abstract sequencing unit; no fixed PPQN/time signature is imposed yet.
2. Factories accept exactly `signed char`, `unsigned char`, `short`, `unsigned short`, `int`, `unsigned int`, `long`, `unsigned long`, `long long`, and `unsigned long long` (including cv-qualified inputs), matching `std::in_range`'s standard signed/unsigned integer contract. Plain `char`, `wchar_t`, `char8_t`, `char16_t`, `char32_t`, `bool`, floating-point, enum and pointer inputs are compile-time unsupported. Explicit caller conversion from character data is a caller responsibility, not validation of the original character input. Factories check representability **before narrowing**, then check the domain range. No unchecked/default boundary constructors. Floating values are compile-time unsupported rather than rounded. `Velocity` is 1..127; zero is not an authored note velocity. `NoteId` and `ClipId` are distinct nonzero 32-bit types. Note IDs are unique within one Clip; project-wide ClipId uniqueness cannot be checked without a project aggregate. IDs are explicit inputs, not generated/discovered.
3. `Pitch` is a signed 32-bit chromatic semitone index. It accepts negative indices and values above 127. This is a provisional representation, not an acoustic range or MIDI limit; MIDI/CV/synth realization limits belong in adapters. Microtonal pitch is not modeled here. Velocity's 1..127 encoding is a reversible representation choice, not a reason to limit pitch to MIDI.
4. `Note::create` checks finite onset + duration without overflow. `advance` uses subtraction before addition; failure is `Overflow`, not wrap/clamp. End may equal `UINT32_MAX`; endpoints beyond it are rejected, even if modulo-loop playback could otherwise be described. Wider timeline requirements can revise this bound later.
5. Articulation is **`FiniteGate(positive duration) | SustainedLoop`**. No constructor/import heuristic changes a loop-length finite gate into sustain. Sustained onset is exactly zero, reflecting both manuals' first-column drone gesture and P009-S. Sustain coverage is the containing clip loop, not a duplicated numeric duration. Conditional sustains are valid authored values.
6. Every onset must be inside the half-open loop `[0, loopLength)`. Finite tails may cross the boundary and may exceed one loop; they retain their full duration, never truncate, wrap into extra onsets, or become sustain. Future performance must decide instance/gate handling explicitly, not infer sustain from equality. This allowance implements the value distinction in P004, **not** its playback behavior.
7. Clip rejects duplicate NoteId regardless of pitch/time and duplicate `(pitch, onset)` regardless of identity/condition. Same-onset chords on different pitches are valid. At most one sustained note per pitch, with no other note on that pitch. This excludes ambiguous same-pitch sustain/finite ownership for the first slice. Future row/voice design may relax it with explicit tests.
8. Finite overlaps on the same pitch at distinct onsets are permitted and retained, not merged or silently shortened. The aggregate records authored intent; P012's next-onset gesture clamp is an editing operation, not implemented here. Realization of overlapping same-pitch gates is unverified and will require an explicit performance/adapter policy. No aggregate overlap policy is claimed to be official.
9. Empty clips are valid. Clip owns a **copy** of the supplied note span; moving a caller vector into shared storage is deliberately avoided because retained caller pointers could mutate it. Input order is retained, not a hidden scheduling order. Validation is deterministic in input order, with duplicate-ID checks before same-pitch collisions. Runtime stable sorting/batching is a later concern.
10. Note/Clip expose no field setters or mutable container references. Getters return checked values/variants by value or a const note span. Rvalue Clip span access is deleted to avoid the common temporary-view lifetime bug. Copy/move construction is allowed; assignment is deleted for both authored values, including to prevent a partially failed allocating Clip assignment from violating aggregate invariants. Replacement constructs a new value; copies own separate note storage. Const spans require their owning clip to remain alive and not moved from, as with ordinary C++ containers.
11. Authored condition is the exclusive alternative `Always | FreshPercent | LatchedPercent | Iteration`. Fresh/latched percentage accepts 5..95 in steps of 5; 100% is expressed as Always, not a competing probabilistic alternative. Iteration accepts exactly the 35 alternatives `1 <= N <= M`, `2 <= M <= 8`. No evaluation, random draws, history, codec bytes, combined/fill conditions or multiplication are present.

Construction errors use `std::expected<..., ValidationError>`; invalid input produces no aggregate and no mutation to input/existing clips. Ownership allocation may throw on exhaustion; the model is not an allocation-free ISR/audio API. Clip validation is O(n²) for simplicity without a second indexing structure. Scalability/real-time suitability is not established. Values/variants contain no pointers to legacy/device state.

Alternatives rejected for now: unchecked primitive constructors, borrowed mutable note storage, MIDI-only pitch, duration-equality drone inference, automatic collision repair, storing playback history in the clip. These choices are reversible by updating A009, construction tests and future adapters; no legacy format compatibility is promised.

## Behavior coverage and sources

Sources were selectively read from the reviewed T002 handoff, not re-certified as exact official-release source:

- CORE-003: OFFICIAL-OLED-4.1 step recording PDF 46 / printed 40 and length PDF 54 / printed 48. `Composition.Core003OneAuthoredHeadAndFiniteTailNotRepeatedOnsets` verifies one authored onset with a finite tail. **No gesture/head-tail display/undo implementation or coverage.**
- CORE-004: both official guidebooks, §3.6 length PDF 54 / printed 48, plus policy P004 in `sequencing-research.md` / `sequencing-contracts.json`. `Composition.Core004FullLengthFiniteDoesNotBecomeSustain`, `FiniteCrossBoundaryAndMultipleLoopGatesRemainFinite`, `NoteRejectsEndpointOverflowAndNonzeroSustainOnset`, and `ConditionalSustainsAreValidAuthoredValues` cover the representation and construction only. **No drone playback, no-retrigger, release, window partition, conditional retry or sample capability trace is tested.**
- P009/P014: original mutually exclusive conditions, both manuals §3.11 PDF 70–71 / printed 64–65. `Values.PercentageAlternativesAreCheckedNotEvaluated` and `All35OriginalIterationAlternativesAndInvalidBounds` test construction only, not correlated probability, latching or iteration execution. Multiplication restrictions are not implemented/tested.
- Remaining tests cover boundaries/narrowing, checked addition, pitch freedom, loop/collision validation, order retention, copied ownership and nonmutation on rejection. Static assertions prevent default/unchecked note and clip construction, assignment and mutable getter APIs. A worker API review additionally removed authored Note/Clip assignment before the final repeated runs; no test was removed.

## Executed worker evidence

Environment: Linux WSL2 `6.18.33.2-microsoft-standard-WSL2`, x86_64, Ubuntu GCC/G++ 14.2.0 (`14.2.0-4ubuntu2~24.04.1`), libstdc++ from that toolchain, CMake 3.28.3, Ninja 1.11.1. Both ABI builds used C++23 and Debug; source library warnings include `-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Werror`.

Exact configure/build/test commands (executed for each explicit `bits` value 64 and 32; logs redirected to `/tmp/t003-config<bits>.log`, `/tmp/t003-build<bits>.log`, `/tmp/t003-test<bits>.log`):

```sh
cmake -S tests/core -B /tmp/build-rethink-core-t003-64 -G Ninja -DCMAKE_C_COMPILER=gcc-14 -DCMAKE_CXX_COMPILER=g++-14 -DCMAKE_BUILD_TYPE=Debug -DCMAKE_EXPORT_COMPILE_COMMANDS=ON -DCMAKE_C_FLAGS=-m64 -DCMAKE_CXX_FLAGS=-m64
cmake --build /tmp/build-rethink-core-t003-64 -j 2
ctest --test-dir /tmp/build-rethink-core-t003-64 --no-tests=error --verbose
cmake -S tests/core -B /tmp/build-rethink-core-t003-32 -G Ninja -DCMAKE_C_COMPILER=gcc-14 -DCMAKE_CXX_COMPILER=g++-14 -DCMAKE_BUILD_TYPE=Debug -DCMAKE_EXPORT_COMPILE_COMMANDS=ON -DCMAKE_C_FLAGS=-m32 -DCMAKE_CXX_FLAGS=-m32
cmake --build /tmp/build-rethink-core-t003-32 -j 2
ctest --test-dir /tmp/build-rethink-core-t003-32 --no-tests=error --verbose
```

| Check | Result / exit | Actual coverage |
|---|---|---|
| Initial 64-bit configure | pass / 0 | Dependency fetch + CMake generation |
| Initial 64-bit build | fail / 1 | Test code passed expected directly to CppUTest CHECK, which needs an explicit bool/has_value. Duplicate instrumentation define also warned. Fixed test conversion and removed duplicate define; no core acceptance tests removed. CTest not-run for this failed attempt. |
| Final 64-bit configure, build, CTest | pass / 0 each | `CoreTests`: 20 tests, 382 checks, 0 ignored; 1/1 CTest entry |
| 32-bit configure, build, CTest | pass / 0 each | `CoreTests`: 20 tests, 382 checks, 0 ignored; 1/1 CTest entry |
| Worker boundary / compile-source sanity | pass / 0 | Trusted helper functions only, both databases, 37 compilation units each; approved core includes and only core/tests/pinned CppUTest sources; `-m64`/`-m32` present on every compiled source |
| ELF header observation | pass / 0 | `readelf -h`: ELF64 x86-64 and ELF32 Intel 80386 |
| Supervisor complete trusted gate / independent review | not-run by worker | Supervisor owns these; no commit/diff gate acceptance claim |
| Firmware, legacy regression, hardware, timing, sanitizers, quantitative code coverage | not-run / hardware-unverified | No firmware wiring; host value tests cannot certify musical playback or device timing |

Exact read-only worker boundary/source sanity command (not the complete supervisor `gate`):

```sh
python3 - <<'PY'
import importlib.util, json
from pathlib import Path
spec = importlib.util.spec_from_file_location('core_gate', 'scripts/rethink/core_gate.py')
m = importlib.util.module_from_spec(spec)
spec.loader.exec_module(m)
root = Path('/workspace')
m.check_boundary(root)
print('Worker boundary check: PASS')
for bits in (64, 32):
    build = Path(f'/tmp/build-rethink-core-t003-{bits}')
    commands = json.loads((build / 'compile_commands.json').read_text())
    m.validate_compile_sources(root, build, commands, bits)
    print(f'Worker source/architecture check -m{bits}: PASS ({len(commands)} compilation units)')
PY
readelf -h /tmp/build-rethink-core-t003-64/CoreTests | grep -E 'Class:|Machine:'
readelf -h /tmp/build-rethink-core-t003-32/CoreTests | grep -E 'Class:|Machine:'
```

An earlier diagnostic command invoked missing `python` and missing `file` (each command exit 127); repeated successfully using `python3` and `readelf`. An initial log-printing `tail -25` command also failed (exit 1); reruns used `tail -n`. These environment/diagnostic failures are not recorded as test passes.

## Independent-review input-contract repair

Repair base revision: `06ce339d005930adacd32b42e4d67b3c47802936`, plus uncommitted changes to `src/core/composition.hpp`, `tests/core/composition_test.cpp`, this ledger and `behavior.md`. No commit was created. The prior independent review requested revision: `std::integral` admitted character types unsupported by `std::in_range`. A009 now deliberately restricts boundary inputs to the ten standard signed/unsigned integer types rather than adding character conversion semantics. The same constraint applies to checked values, Percent and both Iteration arguments. No range, aggregate, articulation or condition invariant was relaxed.

Compile-time requires-expression tests cover every factory and each Iteration argument: all ten types accepted; bool, all five plain/wide/UTF character types, float/double, enum and pointer rejected at overload resolution. Cv-qualified input checks are included. `Values.SignedAndUnsignedByteInputsCheckBeforeNarrowing` adds runtime checks for supported byte integers, including negative minima, unsigned maxima, zero identity/duration, velocity 127/128, percentage bounds and mixed signed/unsigned iteration inputs. No newly supported types were added; these tests close gaps in coverage of already-supported byte types.

Fresh worker commands (all six exited **0**, logs `/tmp/t003-repair-{config,build,test}{64,32}.log`):

```sh
cmake -S tests/core -B /tmp/build-rethink-core-t003-repair-64 -G Ninja -DCMAKE_C_COMPILER=gcc-14 -DCMAKE_CXX_COMPILER=g++-14 -DCMAKE_BUILD_TYPE=Debug -DCMAKE_EXPORT_COMPILE_COMMANDS=ON -DCMAKE_C_FLAGS=-m64 -DCMAKE_CXX_FLAGS=-m64
cmake --build /tmp/build-rethink-core-t003-repair-64 -j 2
ctest --test-dir /tmp/build-rethink-core-t003-repair-64 --no-tests=error --verbose
cmake -S tests/core -B /tmp/build-rethink-core-t003-repair-32 -G Ninja -DCMAKE_C_COMPILER=gcc-14 -DCMAKE_CXX_COMPILER=g++-14 -DCMAKE_BUILD_TYPE=Debug -DCMAKE_EXPORT_COMPILE_COMMANDS=ON -DCMAKE_C_FLAGS=-m32 -DCMAKE_CXX_FLAGS=-m32
cmake --build /tmp/build-rethink-core-t003-repair-32 -j 2
ctest --test-dir /tmp/build-rethink-core-t003-repair-32 --no-tests=error --verbose
```

Environment observed again: Linux WSL2 `6.18.33.2-microsoft-standard-WSL2`, GCC 14.2.0 (`14.2.0-4ubuntu2~24.04.1`), CMake 3.28.3, Ninja 1.11.1; GCC/libstdc++ C++23 Debug builds. Both runs passed **CoreTests: 21 tests, 403 checks, 0 ignored; 1/1 CTest entry**. This covers the standalone authored-value target and compile-time factory API, not firmware or musical execution. Complete trusted gates, compile-source inspection, independent review and integration are supervisor-owned and were not rerun by this repair worker. Sanitizers, quantitative coverage, legacy regression, scheduler/edits/devices and hardware timing remain not-run/hardware-unverified. Historical evidence above is retained as historical, not substituted for these fresh results.

## Handoff / limitations

Review should focus on A009 collision choices, ownership, input-before-narrowing checks and the finite/sustain distinction. No standalone test success is musical drone acceptance. T004 can consume validated snapshots for edits; T005 must implement P004 with explicit runtime state and event traces. Allocation limits, PPQN, kit rows, microtonality, adapter range validation, full project identity scopes, persistence and hardware behavior remain future decisions. No publishing, committing or flashing was performed.
