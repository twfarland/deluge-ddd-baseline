# T013 — cursor-boundary active snapshot publication

Status: implemented, worker-tested; **supervisor gates, independent review and integration pending**. Base revision `d6efa3e9486bd8fa80aa15fd9c5f9cbcc4b9cc7d` plus uncommitted T013 files. Only portable cursor-boundary publication/reconciliation is implemented. No commit, publishing, flashing or protected policy/harness changes.

## A014 — functional owned publication under P015

Consumed the complete readonly `.agent-context/publication-policy.md` (protected normative P015), scope/architecture/behavior, existing composition/editing/performance APIs and selectively the T005/T006/T007 ledgers and test fixtures. P015 is reversible **fork policy**, not exact official/historical live-edit parity. Official drone intent remains guidebook §3.6, PDF 54 / printed 48; the detailed publication behavior is P015, not an invented manual claim.

`publishClip(const ClipPlayer&, expectedBefore, after, at)` in `src/core/performance.hpp/.cpp` returns `expected<PublishedClip, PublicationError>`. `PublishedClip` owns a replacement player and release vector. `snapshot()` returns an owned Clip inspection value. Clip remains immutable/nonassignable; no shared ownership, command framework, callbacks or service discovery were added. The shell constructs/adopts the replacement, applies its releases once, and retires the old player; continuing both against one sink is invalid shell usage. Activation uniqueness remains shell-owned. This is not a hardware/thread swap or a transaction with an external sink.

### Validation and atomicity

Precedence: **InvalidCursor → WrongClip → StaleClip → Stopped → LoopResize → TimeOverflow**. Cursor must equal the committed cursor, even while stopped. Expected/current/after IDs must agree. Complete semantic snapshot equality uses T004's value/ABA policy: restored equal values are accepted, not a monotonic revision counter. Publication requires active state and identical loop length. Overflow of any initial origin + new authored onset rejects, even if reconciliation has privately staged releases. Inputs and output observability remain unchanged on errors and allocation exceptions; all staging is local. Allocation exceptions propagate, not typed errors. No allocation-failure injection was run.

### Sounding and future-onset invariants

- Match ownership by NoteId. Removal, pitch change or finite/sustain kind change releases each old instance once at the cursor, with original identity/pitch/velocity. Finite natural releases exactly at the cursor are drained too. The batch contains only Off events in existing pitched-lane, NoteId, original-onset order. The next nonempty schedule may emit cursor On events after that batch; repeated publications follow shell order.
- Every retained finite overlap keeps its promised release, onset and original velocity. Duration/velocity/condition/onset edits affect future instances only. A retained sustain keeps its suppression and cannot reevaluate or retrigger after a property edit. Removed/replaced voices are not resurrected by undo; only a subsequent eligible head can sound.
- Copy activation, origin, cursor and ConditionHistory unchanged; repeat index continues from origin. Publication evaluates no conditions and draws no tickets. Stop/restart retain their existing reset/new-activation semantics and use the newly owned snapshot.
- Rebuild pending onsets in new authored order. The first occurrence at or after cursor is calculated by checked initial addition and `ceil((cursor-initial)/length)`, expressed as quotient plus nonzero remainder without overflow-prone addition. Check multiplication against remaining uint64 range before adding. No tick/loop traversal and no retroactive head/tail voice or audition. An exhausted subsequent horizon is null; a valid UINT64_MAX occurrence stays pending. Finite off overflow remains a later atomic schedule error.
- Cost is approximately O(S*N + N*S), plus owned snapshot/state copies, for sounding S and authored notes N. Host vectors and arbitrary finite overlap/event volume are unbounded. This is not bounded-allocation/RT realization.

## Executable evidence

All prior 71 core tests and all previous source test files remain unchanged. Existing pinned CppUTest `eccbc2190c672e598c1dd2bf5e4295f5ba27aad1` is retained; no third framework.

`tests/core/publication_test.cpp` adds **16 tests** covering canonical same-boundary natural/deletion/pitch/kind Offs; overlap release identities and retained old deadlines/velocity; finite onset/condition/length changes; sustain suppression and conditional insertion/replacement retries; future heads before/equal/after cursor with nonzero origin and reordered input; huge-distance exhausted/MAX/initial-overflow horizons; later finite-off overflow; rejection precedence and immutable success/failure inputs; temporary caller snapshot lifetimes; semantic undo/redo at one cursor; history/phase/activation with exact scripted subsequent consumption; identical publication draining only due releases; and matching combined traces/final runtime/draw counts across whole and 1..12-tick schedule partitions with identical publication/undo boundaries.

`tests/core/live_edit_play.cpp` is **CoreLiveEditPlay**, a real executable and CTest entry. It runs T004 deletion, scheduling, publication, T004 undo, publication again at the same cursor, forward scheduling and stop into a shell-owned recording sink. It asserts the complete eight-event trace with identity/pitch/velocity and full stopped runtime ownership/history/pending state plus snapshot; mismatch exits nonzero. Declared trace: drone On 0, finite On 2, drone Off 4 (delete), finite Off 5, restored drone On 8, finite On 10, finite Off 12 and drone Off 12 (stop). Restored drone does not start retroactively at 4. CoreEditPlay is unchanged and independently still asserts its six-event trace.

## Actual worker commands/results

Environment: Linux `6.18.33.2-microsoft-standard-WSL2`, x86_64 GNU/Linux; Ubuntu GCC/G++ 14.2.0 (`14.2.0-4ubuntu2~24.04.1`), libstdc++ C++23, CMake 3.28.3, Ninja 1.11.1. Fresh build directories in `/tmp`, not tracked source. Exact commands executed with each literal bits value **64** and **32**:

```sh
cmake -S tests/core -B /tmp/t013-core-${bits} -G Ninja \
  -DCMAKE_C_COMPILER=gcc-14 -DCMAKE_CXX_COMPILER=g++-14 \
  -DCMAKE_BUILD_TYPE=Debug -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
  -DCMAKE_C_FLAGS=-m${bits} -DCMAKE_CXX_FLAGS=-m${bits}
cmake --build /tmp/t013-core-${bits} -j 2
ctest --test-dir /tmp/t013-core-${bits} --no-tests=error --verbose
```

Logs: `/tmp/t013-config{64,32}.log`, `/tmp/t013-build{64,32}.log`, `/tmp/t013-test{64,32}.log` (native build/test logs overwritten by final rerun). Initial native build/test passed 84 tests / 5763 checks and both demos. Added three hardening tests without changing production implementation or weakening any tests; rebuilt native and reran CTest, then configured/built/tested fresh 32-bit. No configure/build/test failures occurred.

| Worker check | Exit/result | Target coverage |
|---|---|---|
| Fresh 64-bit configure; initial and final build/CTest | 0 each / pass | Final CoreTests **87 tests / 5788 checks**, 0 ignored/filtered; both self-checking demos; **3/3 CTest entries** |
| Fresh 32-bit configure/build/CTest | 0 each / pass | Same **87 tests / 5788 checks**, both demos; **3/3 CTest entries** |
| ELF inspection below | 0 / pass | All three executables ELF64 x86-64 versus ELF32 Intel 80386 |
| `git diff --check` | 0 / pass | Whitespace only |
| Supervisor gates, independent review/integration | not-run by worker | Supervisor-owned; worker evidence is not acceptance |

Additional exact inspection commands:

```sh
uname -srmo
g++-14 --version | head -1
cmake --version | head -1
ninja --version
for bits in 64 32; do
  for target in CoreTests CoreEditPlay CoreLiveEditPlay; do
    readelf -h /tmp/t013-core-$bits/$target | grep -E 'Class:|Machine:'
  done
done
git diff --check
```

Final worker diff inspection checked local staging/exception atomicity, release order/short-circuit missing-note access, sustain suppression, ceil/multiply horizon arithmetic and permitted file scope. This is **not independent review**; time/budget remains for supervisor review.

## Explicit limits

CORE-004/CORE-015 gain only host publication removal/pitch/kind release, retained finite promises/sustained ownership, cursor-due release and future-head/history preservation. Seek, resize, mute/rows, device/audio wiring, sample CUT/stretch, persistence, production interaction/history and bounded RT remain deferred. No concurrent hardware adoption protocol or external sink failure atomicity. Sanitizers, allocation-failure injection, measured coverage percentages, legacy regression, firmware, audio, physical gestures and hardware timing were not run; **hardware-unverified**. No exact historical parity, audible equivalence or device readiness claim follows from these tests.
