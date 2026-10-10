# T004 — atomic semantic note edits and reversible changes

Status: accepted by independent read-only review and integrated at `755238e607a8d899dcba3a772e53192308e39891` in run `20261010T073013Z-731bd164`. Trusted GCC14 C++23 Debug builds independently passed 33 tests / 554 checks in each 64-bit and 32-bit ABI, with no ignored/filtered tests, plus boundary/compile-source checks. Review found no unresolved findings. Worker evidence below remains separate from supervisor acceptance. Scope `official-core-4x`. Base revision `574532c14c5158e9b73d04e415ca62085a5ea470` plus the uncommitted T004 working-tree files below; no candidate commit was created. These results are not supervisor acceptance or firmware evidence.

## A010 — small checked commands over immutable snapshots

Context: T003's accepted immutable Note/Clip values and invariants remain unchanged. Editing must not treat a tail as a separate onset or borrow mutable composition storage. A004 permits current-state aggregates and reversible changes, not event sourcing.

Decision:

- `src/core/editing.hpp` / `.cpp` add `EnterNote`, `ToggleHead`, `DeleteNote`, and `SetLength`. The shell chooses IDs, selection and input mapping. `EnterNote` takes an already validated authored Note; the aggregate still checks identity/onset/sustain collisions. An empty step maps to EnterNote, an occupied head to ToggleHead; ToggleHead does not perform hidden hit-testing or generate IDs.
- `NoteTarget` contains the complete expected Note, an explicit Head/Tail discriminator and an absolute authored tick. Identity must exist and the full note must match. A head must equal its onset; a tail is strictly after onset and strictly before the finite endpoint (or loop endpoint for sustain). Endpoint ticks are not tails. Tail ticks are unwrapped authored positions, not modulo physical grid coordinates. Deletion/toggle requires a head. A tail length change replaces one note, never enters another onset.
- `SetLength` supplies a positive checked duration and explicitly requests a finite gate, retaining identity, pitch, velocity and condition. It can shorten a conditional sustain without losing the condition, and undo restores the explicit sustain. Finite duration equal to loop length is still finite. Overflow rejects **before** any clamp. P012 extension clamps at the nearest greater same-pitch authored onset, independent of input order; other pitches do not clamp. Shortening existing overlaps does not silently repair them. Wrapped next-onset clamp and physical endpoint mapping are not implemented; ordinary finite cross-loop/multiple-loop duration remains representable under A009.
- `editNotes(clip, expectedClipId, commands)` checks clip identity, evaluates commands sequentially in privately owned staging, and validates every intermediate aggregate. A later target must describe the staged note at that point. Any error returns no change set; the supplied clip and all caller-owned undo state are untouched. Even a remove-then-enter transaction must have valid intermediate states; final-state-only collision repair is not supported. Empty transactions are valid identity changes.
- `NoteChangeSet` can only be constructed by a successful transaction. It owns independent validated whole before/after clips, exposes lvalue-only const references and has no assignment or mutable snapshot access. `undo(current)` requires exact equality with after; `redo(current)` requires exact equality with before. Wrong ClipId is reported separately from stale semantic state. Both return a new owned Clip or an error, without mutating inputs/change set. Equality includes note order, IDs, loop length and every authored field, not just visual similarity.
- The shell owns history stacks/cursors and publication. It must publish the returned clip and advance its cursor only after success (and arrange any potentially throwing history allocation before publication). No mutable history object, universal command bus, replay log, callback or borrowed mutable span enters this API. Semantic preconditions deliberately do not detect ABA: returning to an exactly equal value is valid again, as needed for undo/redo cycles. No revision token or project-wide ClipId uniqueness is claimed; shell identity reuse discipline remains required.

Alternatives rejected: in-place container edits, duration-equality sustain inference, physical pad discovery, generic event sourcing, and putting audition or transport state into editing. Whole snapshots trade memory/copying for a narrow auditable first API. Allocation failures may throw; all modified state is local, so supplied clips/history remain untouched, but there is no typed out-of-memory diagnostic. This is not an ISR/audio-thread or allocation-bounded API. Aggregate validation retains T003's O(n²) cost; staging copies once per command and change sets copy whole clips. No capacity/timing claim is made.

## Source-linked coverage

No behavioral research was restarted. Selectively consumed P012/P004 in `sequencing-research.md` and `sequencing-contracts.json` and the T003 ledger. Official guidebooks §3.4 step recording PDF 46–48 / printed 40–42 and §3.6 note length PDF 54 / printed 48 are the handoff citations; exact official source-release equivalence remains unverified.

`tests/core/editing_test.cpp` adds 12 deterministic CppUTest tests:

- CORE-001: enter, head toggle/remove, explicit delete, repeated undo/redo semantic restoration.
- CORE-003 / partial CORE-012: verified head versus tail targets, tail shortening with exactly one onset, head extension/neighbor clamp, cross-loop finite lengths, immutable input and owned change-set copies.
- Checked failures: missing/stale note, wrong clip, wrong target tick/part, duplicate identity/onset, outside-loop onset, sustain collision and endpoint overflow before clamp.
- Whole-transaction rejection after successful staged commands; subsequent stale staged target rejection; supplied composition and fixture-owned history/cursor unchanged; the previous change remains undoable/redoable. Sequential successful multi-edit and empty transactions are tested.
- Undo/redo reject stale states in both directions, wrong identities in both directions, loop-length changes and changed authored length. Rejection does not consume/mutate the change set.
- Conditional sustain enter, explicit finite shortening, condition retention and undo restoration. P004 playback/release is **not** tested or implemented.
- CORE-012 recording-effects fixture: stopped held semantic selection delegates audition on/off; running step entry/length changes do not; dedicated audition delegates on/off in either state. Repeated release emits no duplicate off. This is explicitly a **fixture-only shell interaction mapping**, not production interaction code or physical UI implementation. Core edits never receive the recording sink. No clocks/RNG/display/devices/audition/transport/globals are used in editing.

`tests/core/composition_test.cpp` is unchanged: all 21 T003 runtime tests and compile-time boundary/ownership/lifetime checks are retained. CoreTests and the existing immutable CppUTest pin are reused; only the two CMake source lists changed. No legacy/firmware target wiring changed.

## Executed worker evidence

Environment: Linux WSL2 `6.18.33.2-microsoft-standard-WSL2`, x86_64; Ubuntu GCC/G++ 14.2.0 (`14.2.0-4ubuntu2~24.04.1`) and its libstdc++ C++23 library; CMake 3.28.3; Ninja 1.11.1. Debug builds; core warnings remain `-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Werror`.

Exact commands executed (logs `/tmp/t004-config{64,32}.log`, `/tmp/t004-build{64,32}.log`, `/tmp/t004-test{64,32}.log`):

```sh
cmake -S tests/core -B /tmp/build-rethink-core-t004-64 -G Ninja -DCMAKE_C_COMPILER=gcc-14 -DCMAKE_CXX_COMPILER=g++-14 -DCMAKE_BUILD_TYPE=Debug -DCMAKE_EXPORT_COMPILE_COMMANDS=ON -DCMAKE_C_FLAGS=-m64 -DCMAKE_CXX_FLAGS=-m64
cmake --build /tmp/build-rethink-core-t004-64 -j 2
ctest --test-dir /tmp/build-rethink-core-t004-64 --no-tests=error --verbose
cmake -S tests/core -B /tmp/build-rethink-core-t004-32 -G Ninja -DCMAKE_C_COMPILER=gcc-14 -DCMAKE_CXX_COMPILER=g++-14 -DCMAKE_BUILD_TYPE=Debug -DCMAKE_EXPORT_COMPILE_COMMANDS=ON -DCMAKE_C_FLAGS=-m32 -DCMAKE_CXX_FLAGS=-m32
cmake --build /tmp/build-rethink-core-t004-32 -j 2
ctest --test-dir /tmp/build-rethink-core-t004-32 --no-tests=error --verbose
readelf -h /tmp/build-rethink-core-t004-64/CoreTests | grep -E 'Class:|Machine:'
readelf -h /tmp/build-rethink-core-t004-32/CoreTests | grep -E 'Class:|Machine:'
git diff --check
```

| Check | Result / exit | Coverage |
|---|---|---|
| 64-bit configure / build / CTest | pass / 0 each | CoreTests: 33 tests, 33 ran, 554 checks, 0 ignored, 0 filtered; 1/1 CTest entry |
| 32-bit configure / build / CTest | pass / 0 each | Same 33 tests / 554 checks; no test exclusions |
| ELF inspection | pass / 0 | ELF64 x86-64 and ELF32 Intel 80386 |
| Whitespace diff check | pass / 0 | Tracked diff whitespace, not behavioral acceptance |
| Trusted boundary/build gates / independent review / integration | not-run by worker | Supervisor owns these; `core_gate.py` was read, not invoked |
| Instrumented coverage, sanitizers, legacy regression, firmware, hardware/timing | not-run / hardware-unverified | No firmware adapter or performance implementation |

The configure/build/test commands were executed in a loop with `&&` chaining per ABI; both ABI chains exited 0 on their first runs. Tests validate semantic editing/value invariants, not physical gestures, audible output or real-time behavior. No acceptance tests were removed or relaxed.

## Remaining work / handoff

Full UI remains deferred: quick/long tap timing, pending-delete cancellation, blurred/range selection, head-only capability, physical pad/encoder mappings, display/LED timing and wrapped endpoint handling need the future interaction slice. Cross-screen repetition, playback/publication scheduling, late-start, active-sustain release and probability execution are not implemented. The shell must coordinate edit publication/history; this slice supplies pure validated values, not a wired application. No commit, publish, installation or flashing was performed. Supervisor review should focus on target preconditions, snapshot ownership, atomic rejection and the explicit limited next-onset clamp policy.
