# T007 — captured cross-screen scope and atomic repeated edit plans

Status: independently accepted and integrated at `3af38476c59dbd0875b81978c65cb5b8bfe95d9b` in run `20261010T203132Z-de63ba11`. Fresh GCC14 C++23 Debug gates passed 70 tests / 5409 checks and the unchanged CoreEditPlay trace in each 64-bit and 32-bit ABI, plus boundary/compile-source checks. Read-only review accepted with one low test-hardening suggestion: mixed-pitch correspondents at identical repeated positions.

Test-only follow-up adds that isolation fixture for deletion, length, velocity and condition plans, including whole-gesture undo restoration. It is separate from the independently reviewed production revision and does not change production code. Full trusted core-cross-screen gates passed again at `f4907159`: fresh 64-bit and 32-bit builds each ran 71 tests / 5450 checks plus the unchanged CoreEditPlay trace (2/2 CTest entries), with boundary/compile-source checks, exit 0. Logs are retained under `.agent-runs/bootstrap/core-pitch-isolation-followup/`. The follow-up adds no production source changes. Scope profile: `official-core-4x`. Base revision `60c564e18eb37c874d09a5b4f391fb16505ed02d` plus uncommitted T007 changes. No commit, publication or hardware flashing.

## Contract and decisions

Consumes reviewed P006 and P012 in `sequencing-research.md` and `sequencing-contracts.json`; research was not restarted. Both official guidebooks §3.10, PDF 68–69 / printed 62–63 support clip-specific enablement and locked interval. P012's §3.4/§3.6 citations (PDF 46–48, 54 / printed 40–42, 48) support distinct head/tail gestures and extension clamp. Atomic collision policy, snapshot checking and resize normalization are chosen fork policies, not proof of exact historical-release equivalence.

- `CrossScreenScope` in `src/core/editing.hpp` is an owned **editor metadata** value keyed by `ClipId`, containing explicit `Disabled | Enabled(TickDuration)` alternatives. Positive interval is enforced by the existing checked duration type. It is not a field on authored `Clip`, not player state and not a global registry. Shell owns each clip's metadata; project persistence/import/wiring remains future work.
- Activation receives the visible tick span explicitly and captures only when smaller than the loop. Calling activation while enabled does not replace its capture, even with a different later zoom/span; deactivation discards the capture and subsequent activation captures anew. Normalize after resize retains the interval unless it is >= the new length, then disables. Activation on an already enabled resized scope normalizes without recapturing. Wrong-clip activation/normalization/planning rejects. An obsolete enabled interval passed to planning rejects rather than silently falling back to a different gesture.
- `correspondingPositions` checks selected t is inside the loop, then produces ascending `t % I + k*I` in `[0,loopLength)`. Disabled scope produces only t. Wide stepping avoids uint32 overflow; nonmultiple loop lengths have no off-loop trailing copy. No visible viewport/scroll input is needed to edit hidden positions.
- **Pitched-slice limitation:** there are no independent row loops in the composition model. Planning uses the clip loop for the supplied pitch; it does not fake row discovery or claim P006 row-loop coverage. Arbitrary automation and transport repetition are not APIs here.
- `planRepeatedEdit(current, expected, scope, selected, pitch, edit)` checks whole-clip identity and semantic snapshot equality **before** resolving any targets. Property/deletion commands resolve only authored onsets of that pitch at generated positions. Missing corresponding notes, including a missing selected note, stay absent. Creation must supply exactly one shell-chosen identity per ascending position; no hidden ID generation, callback, clock or RNG.
- Plan output is the existing owned `NoteChangeSet`. `redo(current)` is checked atomic application, `undo(after)` restores every member, and later redo uses the same snapshot check. Replanning with stale expected input rejects, rather than binding later notes and overwriting them. Snapshot preconditions are semantic equality, as in T004: equal restored values are deliberately accepted (not monotonic revision/ABA detection). Metadata changes do not invalidate an already-owned musical plan; it has captured its members and result.
- T004 private staging validates each generated command and intermediate aggregate. Duplicate identity, collision, invalid count, endpoint overflow or unsupported articulation yields no change set, no partial edits and no history/publication effects. Existing input, caller history and scope remain untouched. One returned change set means one semantic undo transaction; no history stack lives in core.
- `SetVelocity` and `SetCondition` extend ordinary checked `NoteEdit`; they retain identity, onset, pitch, articulation and every other property. Repeated length uses T004 `SetLength`, including overflow-before-clamp and next greater authored same-pitch onset clamp. Wrapped next-onset clamp and physical tail endpoint mapping are still not implemented.
- Finite duration equal to loop length remains finite. Enabled repetition of sustained creation or edits targeting a sustained note explicitly rejects with `UnsupportedRepetition` (including deletion/velocity/condition/length). This conservative pitched-slice restriction avoids inventing multiple nonzero-onset drones or an implicit articulation conversion. Disabled scope retains ordinary sustained creation and property/deletion/finite-conversion behavior, with authored original condition alternatives preserved. Enabled finite-note creation colliding with an existing sustain still rejects ordinary aggregate validation.

## Executed local checks

Environment: Linux x86_64 WSL2 kernel `6.18.33.2-microsoft-standard-WSL2`, GCC/libstdc++ 14.2.0 (`Ubuntu 14.2.0-4ubuntu2~24.04.1`), C++23 Debug, CMake 3.28.3, Ninja 1.11.1; existing CppUTest pin `eccbc2190c672e598c1dd2bf5e4295f5ba27aad1`. Fresh build directories `/tmp/t007-core-64` and `/tmp/t007-core-32`. Exact commands (run with each literal bits value 64 and 32):

```sh
cmake -S tests/core -B /tmp/t007-core-${bits} -G Ninja \
  -DCMAKE_C_COMPILER=gcc-14 -DCMAKE_CXX_COMPILER=g++-14 \
  -DCMAKE_BUILD_TYPE=Debug -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
  -DCMAKE_C_FLAGS=-m${bits} -DCMAKE_CXX_FLAGS=-m${bits}
cmake --build /tmp/t007-core-${bits} -j 2
ctest --test-dir /tmp/t007-core-${bits} --no-tests=error --verbose
```

Both configurations, builds and CTest invocations exited **0**. After adding stronger isolation/stale-property checks and the activation-resize clarification, the 64-bit build and CTest were rerun (exit **0** each), then the fresh 32-bit configure/build/test ran (exit **0** each). Final result per ABI: **70 tests / 5409 checks**, 0 ignored/filtered, plus unchanged **CoreEditPlay** six-event trace; **2/2 CTest entries passed**. Initial 64-bit iteration had already passed 70 tests / 5391 checks before these additional assertions; no C++ build or test failures occurred.

Coverage by target: all preexisting 60 value/composition/editing/performance/condition tests and compile-time contracts remain unchanged. `tests/core/cross_screen_test.cpp` adds 10 tests for capture versus later zoom, two clip metadata and edit-plan isolation, disable/reactivate/resize, hidden modulo positions, partial final screen and uint32 stepping, explicit identities, missing correspondents, all four original condition alternatives, length/velocity/property retention, next-onset clamp, creation collision/duplicate/count/overflow after a valid member, property overflow after a valid member, whole-gesture undo/redo, stale apply/undo/redo/replan and sustained rejection/disabled retention. This is behavioral fixture coverage, not instrumented code coverage.

Read `scripts/rethink/core_gate.py`. Executed its read-only boundary/compile-source/registration helpers (not the supervisor's full candidate gate):

```sh
python3 - <<'PY'
import json, subprocess
from pathlib import Path
from scripts.rethink.core_gate import check_boundary, validate_compile_sources, validate_registration
root = Path.cwd()
check_boundary(root)
for bits in (64, 32):
    build = Path(f'/tmp/t007-core-{bits}')
    validate_compile_sources(root, build, json.loads((build/'compile_commands.json').read_text()), bits)
    data = json.loads(subprocess.check_output(['ctest','--test-dir',str(build),'--show-only=json-v1'], text=True))
    validate_registration(data, demo=True)
print('Boundary, compile sources/ABI flags and CoreTests/CoreEditPlay registration: PASS')
PY
```

Exit **0**, PASS. First attempted the same helper script using `python`; that invocation exited **127**, because this environment has no `python` executable. Retried with existing `python3`; no tools/services installed. `git diff --check` exited **0**.

## Limits / not-run

The worker did not execute supervisor acceptance; the independent gate/review/integration outcome is recorded above. Worker-local results alone are not acceptance. Persistence/save-load/import, production interaction/zoom/scroll/pad discovery, audition/display, history stacks, running publication/reconciliation, independent row loops, automation and transport repetition are **not implemented** here. Host staging/position vectors allocate and can scale with the number of corresponding positions; no bounded RT capacity or allocation-failure recovery guarantee. No firmware build, device timing, audio, hardware test or flashing was run: **hardware-unverified**. Existing CoreEditPlay proves host edit/play behavior only, not live publication or physical UI. No historical dynamic characterization or exact official-release parity claim.
