# T021 — bounded offline sine / discrete ADSR (worker evidence)

## Trusted-gate repair follow-up

The supervisor supplied a failed trusted boundary diagnostic rejecting
`src/core/synthesis.cpp`'s standard `<numbers>` include. This was a genuine
boundary failure despite the preceding worker build/test results. Removed that
include and replaced `2.0 * std::numbers::pi` with the independently specified
binary64-rounded numeric literal `6.283185307179586476925286766559` (two pi).
No envelope, phase, identity, limit, test, demo or observer semantics changed;
no previous source/test/demo/observer was removed. Only `src/core/synthesis.cpp`
and this ledger were edited in this repair. The task context and COMPLETE
readonly synthesis policy were reread. No Git scans or revision command were
run in this repair; revision attribution remains the base recorded below plus
uncommitted task changes, not a newly verified candidate hash.

Fresh sequential Ninja `-j2` repair configurations and executions, all exit 0:

```sh
cmake -S tests/core -B /tmp/t021-repair-64 -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_C_COMPILER=gcc-14 -DCMAKE_CXX_COMPILER=g++-14 -DCMAKE_C_FLAGS=-m64 -DCMAKE_CXX_FLAGS=-m64 > /tmp/t021-repair-64-configure.log 2>&1 && cmake --build /tmp/t021-repair-64 -j2 > /tmp/t021-repair-64-build.log 2>&1 && ctest --test-dir /tmp/t021-repair-64 --output-on-failure > /tmp/t021-repair-64-test.log 2>&1
cmake -S tests/core -B /tmp/t021-repair-32 -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_C_COMPILER=gcc-14 -DCMAKE_CXX_COMPILER=g++-14 -DCMAKE_C_FLAGS=-m32 -DCMAKE_CXX_FLAGS=-m32 -DFETCHCONTENT_SOURCE_DIR_CPPUTEST=/tmp/t021-repair-64/_deps/cpputest-src > /tmp/t021-repair-32-configure.log 2>&1 && cmake --build /tmp/t021-repair-32 -j2 > /tmp/t021-repair-32-build.log 2>&1 && ctest --test-dir /tmp/t021-repair-32 --output-on-failure > /tmp/t021-repair-32-test.log 2>&1
cmake -S tests/core -B /tmp/t021-repair-san -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_C_COMPILER=gcc-14 -DCMAKE_CXX_COMPILER=g++-14 '-DCMAKE_C_FLAGS=-m64 -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie' '-DCMAKE_CXX_FLAGS=-m64 -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie' '-DCMAKE_EXE_LINKER_FLAGS=-fsanitize=address,undefined -no-pie' -DFETCHCONTENT_SOURCE_DIR_CPPUTEST=/tmp/t021-repair-64/_deps/cpputest-src > /tmp/t021-repair-san-configure.log 2>&1 && cmake --build /tmp/t021-repair-san -j2 > /tmp/t021-repair-san-build.log 2>&1 && for target in CoreTests CoreAllocationTests CoreEditPlay CoreLiveEditPlay CoreBoundedPlay CoreHandoffPlay CoreRepositionPlay CoreResumePlay CoreCodecPlay CoreSampleClockPlay CoreRenderPlay; do ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 /tmp/t021-repair-san/$target > /tmp/t021-repair-san-$target.log 2>&1; result=$?; echo "$target:$result"; if [ "$result" -ne 0 ]; then exit "$result"; fi; done
for abi in 64 32; do /tmp/t021-repair-$abi/CoreTests > /tmp/t021-repair-$abi-core.log 2>&1 && /tmp/t021-repair-$abi/CoreAllocationTests -v > /tmp/t021-repair-$abi-allocation.log 2>&1 || exit $?; done
```

Actual repair results: normal 64/32 each **11/11 CTest entries PASS**;
all **11 direct native sanitized binaries PASS**, no diagnostics. CoreTests:
170 tests / 111776 checks native and sanitized, 111778 checks 32-bit. Isolated
allocation: 8 tests / 2063 checks each. Python pathlib/json log extraction
(exit 0) confirms **24 reports / 174 actual faults each**, including render-block
M=3 / 3 failures with unchanged/balanced/sentinel true. All full runs have zero
ignored/filtered tests. Environment commands (exit 0) reconfirmed WSL2 Linux
6.18.33.2, x86_64, Ubuntu GCC/libstdc++14.2.0, CMake3.28.3, Ninja1.11.1.

These are worker reruns, not a rerun or claimed pass of the trusted boundary
gate. Supervisor still owns boundary/Git checks, sanitizer activation controls,
review and integration. Previously disclosed event-lookup complexity limits
remain unchanged. Hardware/audio/RT parity remains unverified; no publishing,
commit, flashing, protected-file edits or global installations occurred.

## Status and provenance

Implemented only the small P023 / CORE-023 realization boundary from the COMPLETE
readonly `.agent-context/synthesis-policy.md`, also published in
[synthesis-contract.md](synthesis-contract.md). Read the task context, AGENTS,
README, scope, architecture, behavior and task dependencies/acceptance.
**Supervisor gates, independent review, Git/diff checks and integration remain
pending and supervisor-owned.** No acceptance or historical equivalence is implied.

`git rev-parse HEAD` returned (exit 0)
`1eb9e0c3834af0df1e87f7a52f93145b8f5c8550`. This ledger describes that base plus
uncommitted worker changes. No commit/publish/flash/global install or broad Git
scan was performed. Authored outputs are only under `src/core/`, `tests/core/`
and `docs/rethink/`. Existing source/test/demo/observer files were not edited;
the two existing CMake lists only add new sources and the eleventh target.
Supervisor owns independent preservation verification. All ten old targets and
23 old allocation reports remain mandatory, alongside CoreRenderPlay/render-block.

Official classic guidebook digital sine (PDF87 / printed81) and amplitude ADSR
(PDF89 / printed83) motivate this slice, as recorded by P023. The discrete shape,
frame timing, phase, equal-tempered pitch, clipping and identity policies are
**explicit fork choices**, not verified original audio behavior. No new manual
inspection or exact official-source provenance is claimed.

## Implementation and contract

- `src/core/synthesis.{hpp,cpp}`, logical `deluge::core::audio`, imports only the
  narrow P022 SampleRate/SampleFrame/SampleEvent DTOs and standard numerical/
  container facilities. There is no player, service, device, clock, UI, filesystem
  or RNG discovery. No extra framework or production allocator architecture.
- Distinct checked AttackFrames, DecayFrames, ReleaseFrames (uint32 including
  zero/MAX), SustainMilli and MasterGainMilli (0..1000) reuse original-integer
  checked factories. SinePatch has private semantic fields and read-only access;
  no floating configuration or unchecked parameter constructors.
- Renderer can only be publicly constructed empty with explicit valid rate,
  patch and origin. It owns cursor and a private independent voice vector.
  Read-only complete inspection includes identity (activation/note/onset/optional
  occurrence), pitch, velocity, phase/step, gated age, last level, releasing flag,
  release age and captured release level. No arbitrary mutable-runtime constructor.
- `renderBlock(const current,begin,end,const events,RenderLimits{frames,voices,events})`
  proposes owned Renderer and vector<float> mono. No commit/sink call. InvalidWindow
  precedes FrameLimit (including size_t width), then entry VoiceLimit, EventLimit,
  then event time/order/kind validation. All validation precedes copying. Events
  must be ordered in the half-open window; all same-frame ordering is preserved.
  Empty/no-event succeeds unchanged with empty PCM; silence has real bounded zeros.
- Interpretation follows input order. On: full retained identity duplicate, pitch
  range/Nyquist, then voice capacity, before growth. Off: unknown, pitch/velocity
  mismatch, then duplicate release. Error enums are explicit. A later private
  failure exposes no partial PCM/state. Exceptions likewise cannot mutate inputs.
- Equal temperament is 440*exp2((pitch-69)/12), chromatic 0..127, strictly below
  rate/2. Phase starts zero, sine is evaluated before phase increment/modulo one.
  Resumed occurrence metadata is identity only, not a phase chase. Velocity/127
  scales each voice; integer milli gain scales the sum; final mono clamps [-1,1].
  Calculations use double; PCM is float. Numeric tolerance is <=1e-6, not an
  across-ABI bit identity promise.
- Gated envelope: (a+1)/A during attack, then 1-(1-S)*(a-A+1)/D during decay,
  then S. A+D is uint64. Positive Off captures last rendered level and renders
  captured*(1-(r+1)/R); the zero final sample retires after rendering. Zero release
  erases before the sample; zero captured level may erase immediately. Silent
  gated identities/phase persist. Same-frame R0 Off frees capacity; positive
  nonzero tails retain capacity. Retired identities may be reused.
- Ages cannot overflow for reachable renderers: total samples from explicit uint64
  origin to cursor MAX are at most UINT64_MAX; release age is bounded by uint32 R.
  Attack/decay branch numerators are bounded durations before conversion to double.
  There is no stealing, implicit tail dropping, automation or hidden duplicate tolerance.

### Explicit implementation limitation for review

Sample mixing is O(frames*voices). This deliberately small vector implementation
also performs **linear retained-voice identity search and erase for events**;
its conservative upper bound is O((frames+events)*voices), plus output/copy work,
not an unconditional O(frames*voices+events) bound as summarized in P023. Finite
frame/voice/event caps still apply exactly, including before copying/growth.
No extra identity index/allocator architecture was introduced to hide this cost.
This is disclosed for supervisor review, not a relaxed acceptance gate or a total
CPU/latency/RT guarantee. An event-index optimization would need its own evidence.

## New executable evidence

`tests/core/render_test.cpp` adds **14 CppUTest tests** (old tests untouched):

- Checked parameter boundaries and compile-time strong parameter/pitch/clock
  separation; no direct unchecked renderer/parameter construction.
- Independent literal numeric PCM for A2,D2,S500,R3 at pitch69/rate8000:
  0, .338737920245, .478067992312, .430371013502, .491143625364,
  .329229446865, .146051113341, 0, 0. Also literal velocity64/gain500
  .08535128699094, both signs of clipping, finite/bounded output, and explicit
  phase/level/identity checks.
- Complete captured .75 release state, .5/.25/0 tail, after-sample retirement;
  zero attack/decay/release, no-prior-sample Off, UINT32_MAX durations/sum,
  silent sustain/gain preserving gated identity and advancing phase.
- Zero/exact/too-small frames/voices/events; entry oversize even empty or freeing
  Off; all documented cap precedence; event half-open/time/order/kind errors;
  real 1000-frame silence; MAX/near-MAX cursors and the additional 32-bit size_t
  rejection checks. InvalidWindow precedes other errors.
- Full ordinary/resumed occurrence, activation and onset identity distinction;
  pitch range and sample-rate Nyquist rejection, high-rate supported extremes.
  Duplicate/unknown/pitch-or-velocity mismatch/repeated Off; errors after prior
  samples/events compare complete input/current state and immediate exact retry.
- Same-frame preserved On/Off order, tail capacity versus R0 reuse, retired
  identity reuse. An actual P022 mapping produces cross-tick frame0 collisions
  and feeds the renderer without sorting Offs ahead of Ons.
- Every split 0..20 and one-frame replay of a meaningful overlapping ordinary/
  resumed/release/retrigger/surviving-voice corpus matches whole PCM (<=1e-6)
  and **complete exact runtime equality**, while full current/events are preserved.
  Returned PCM/state outlive destroyed inputs; independent copies cannot mutate
  original proposals.

Numeric literals were independently generated with Python math, not production
render helpers. Executed helper (exit 0):

```sh
python3 - <<'PY'
import math
lev=[.5,1,.75,.5,.5,1/3,1/6,0,0]
print([round(math.sin(2*math.pi*440*i/8000)*x,12) for i,x in enumerate(lev)])
print(math.sin(2*math.pi*440/8000)*64/127*.5)
PY
```

`tests/core/render_play.cpp`: actual **CoreRenderPlay**, eleventh CTest target.
It encodes an authored probabilistic finite note plus drone against independent
literal 60-byte wire bytes, decodes, then actually edits in a third finite note.
Actual bounded preparation/adoption and stop produce six complete physical events;
explicit 44100/137/96 mapping is checked against independent sample frames
**100,100,502,904,1105,1709**, including full identity/pitch/velocity DTO equality.
Three insufficient frame/voice/event capacities refuse while full renderer/player,
composition, events, patch, clock and tickets remain unchanged. Same-input retry
produces actual owned sine PCM, finite bounds, nonzero energy, all release tails
retired and post-stop silence. Five segmented windows match whole PCM and complete
runtime. All materialization precedes statically checked nonthrowing unique_ptr
shell ownership swaps. Complete final performance/snapshot/trace/one-ticket
consumption also equals actual direct bounded playback plus stop. No hand-built-only
PCM demo, soundcard, WAV/file delivery or audible inference.

`tests/core/render_allocation_test.cpp`: new isolated **render-block** report,
using unchanged observer. Before-state actually sounds, has phase .22, age4 and
last level .5; inputs include old Off and resumed/new overlapping voices.
Positive **M=3** (copy/PCM/voice growth) is measured, then every actual ordinal
throws bad_alloc with no optional result, no partial output, full current/events/
patch preservation and balanced failed intermediates. Immediate retries and M+1
sentinel compare **complete RenderedBlock equality** with the control, plus an
independent numeric first sample and retained identity. An armed FrameLimit failure
observes zero allocations. Existing 23 reports remain; each configuration has
**24 reports / 174 actual faults** (171 old + 3 new), 522 across three configurations.
This is selected replacement-new block evidence, not all allocations/inputs/branches.

## Environment and commands actually executed

Linux WSL2 `6.18.33.2-microsoft-standard-WSL2`, x86_64 GNU/Linux;
Ubuntu GCC/libstdc++ 14.2.0 (`14.2.0-4ubuntu2~24.04.1`), CMake 3.28.3,
Ninja 1.11.1; C++23 Debug; existing pinned CppUTest
`eccbc2190c672e598c1dd2bf5e4295f5ba27aad1`. Version/environment commands
`uname -srmo`, `g++-14 --version | head -1`, `cmake --version | head -1`,
`ninja --version` returned exit 0. Configurations built sequentially, Ninja **-j2**.
All build artifacts/logs are ephemeral `/tmp`, not repository outputs.

Initial configure/build:

```sh
cmake -S tests/core -B /tmp/t021-native -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_C_COMPILER=gcc-14 -DCMAKE_CXX_COMPILER=g++-14 -DCMAKE_C_FLAGS=-m64 -DCMAKE_CXX_FLAGS=-m64 > /tmp/t021-native-configure.log 2>&1 && cmake --build /tmp/t021-native -j2 > /tmp/t021-native-build.log 2>&1
```

Configure exit 0, initial build exit 1. `-Wconversion -Werror` rejected three
implicit uint64 envelope numerator conversions to double in the new source.
Repaired only those conversions with explicit casts; no test/gate was removed.
No base-only test run was made and no base failure is inferred. First successful
build/focused tests/demo (each exit 0):

```sh
cmake --build /tmp/t021-native -j2 > /tmp/t021-native-build-retry.log 2>&1
/tmp/t021-native/CoreTests -g RenderTests -v > /tmp/t021-native-focused.log 2>&1
/tmp/t021-native/CoreAllocationTests -g RenderAllocation -v > /tmp/t021-native-focused-allocation.log 2>&1
/tmp/t021-native/CoreRenderPlay
ctest --test-dir /tmp/t021-native --output-on-failure > /tmp/t021-native-ctest.log 2>&1
/tmp/t021-native/CoreTests > /tmp/t021-native-core.log 2>&1
/tmp/t021-native/CoreAllocationTests -v > /tmp/t021-native-allocation.log 2>&1
```

Fresh 32-bit configuration/build/tests (each exit 0):

```sh
cmake -S tests/core -B /tmp/t021-32 -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_C_COMPILER=gcc-14 -DCMAKE_CXX_COMPILER=g++-14 -DCMAKE_C_FLAGS=-m32 -DCMAKE_CXX_FLAGS=-m32 -DFETCHCONTENT_SOURCE_DIR_CPPUTEST=/tmp/t021-native/_deps/cpputest-src > /tmp/t021-32-configure.log 2>&1
cmake --build /tmp/t021-32 -j2 > /tmp/t021-32-build.log 2>&1
ctest --test-dir /tmp/t021-32 --output-on-failure > /tmp/t021-32-ctest.log 2>&1
/tmp/t021-32/CoreTests > /tmp/t021-32-core.log 2>&1
/tmp/t021-32/CoreAllocationTests -v > /tmp/t021-32-allocation.log 2>&1
```

After adding explicit complete intermediate release and real quantization-collision
coverage and correcting the CPU complexity comment, final retests (each exit 0):

```sh
cmake --build /tmp/t021-native -j2 > /tmp/t021-native-final-build.log 2>&1 && ctest --test-dir /tmp/t021-native --output-on-failure > /tmp/t021-native-final-ctest.log 2>&1 && /tmp/t021-native/CoreTests > /tmp/t021-native-core.log 2>&1 && /tmp/t021-native/CoreAllocationTests -v > /tmp/t021-native-allocation.log 2>&1 && /tmp/t021-native/CoreTests -g RenderTests -v > /tmp/t021-native-focused.log 2>&1
cmake --build /tmp/t021-32 -j2 > /tmp/t021-32-final-build.log 2>&1 && ctest --test-dir /tmp/t021-32 --output-on-failure > /tmp/t021-32-final-ctest.log 2>&1 && /tmp/t021-32/CoreTests > /tmp/t021-32-core.log 2>&1 && /tmp/t021-32/CoreAllocationTests -v > /tmp/t021-32-allocation.log 2>&1
```

Fresh native sanitized configure/build and **direct** binary executions
(each configure/build/binary exit 0):

```sh
cmake -S tests/core -B /tmp/t021-san -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_C_COMPILER=gcc-14 -DCMAKE_CXX_COMPILER=g++-14 '-DCMAKE_C_FLAGS=-m64 -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie' '-DCMAKE_CXX_FLAGS=-m64 -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie' '-DCMAKE_EXE_LINKER_FLAGS=-fsanitize=address,undefined -no-pie' -DFETCHCONTENT_SOURCE_DIR_CPPUTEST=/tmp/t021-native/_deps/cpputest-src > /tmp/t021-san-configure.log 2>&1
cmake --build /tmp/t021-san -j2 > /tmp/t021-san-build.log 2>&1
for target in CoreTests CoreAllocationTests CoreEditPlay CoreLiveEditPlay CoreBoundedPlay CoreHandoffPlay CoreRepositionPlay CoreResumePlay CoreCodecPlay CoreSampleClockPlay CoreRenderPlay; do
  ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 /tmp/t021-san/$target > /tmp/t021-san-$target.log 2>&1
  result=$?; echo "$target:$result"; if [ "$result" -ne 0 ]; then exit "$result"; fi
 done
```

| Worker configuration | Result | CoreTests | Isolated allocation | Targets / reports |
|---|---|---|---|---|
| Fresh native -m64 Debug | PASS | 170 / 111776 checks | 8 / 2063 checks | 11/11 CTest; 24 reports / 174 faults |
| Fresh -m32 Debug | PASS | 170 / 111778 checks | 8 / 2063 checks | 11/11 CTest; 24 reports / 174 faults |
| Fresh native sanitizer flags | PASS direct, no diagnostics | 170 / 111776 checks | 8 / 2063 checks | 11/11 direct binaries; 24 reports / 174 faults |

Full runs: zero ignored/filtered. Focused final native RenderTests: 14 ran,
1793 checks, 156 intentionally filtered. 32-bit adds two width-rejection checks.
The actual logs were parsed using Python3 pathlib/re/json (exit 0), extracting
CppUTest summaries, counting 24 ALLOCATION_SWEEP JSON records and summing 174
failures in each configuration; render-block is M=failures=3 and all preservation/
balance/sentinel flags true. CTest summary extraction confirmed 11/11 in each ABI.
These executions do **not** claim the supervisor's sanitizer activation controls,
compile flag/runtime audit or trusted gate ran.

## Handoff / limitations

- Trusted core-synthesis gates remain mandatory: fresh64/32 all ELEVEN targets,
  ELEVEN direct native sanitized binaries, actual sanitizer controls/compiler
  flags/runtimes and all 24 reports. Review, Git checks and integration: pending.
  The explicit event-lookup complexity discrepancy above requires review; it is
  not concealed by test success.
- Planning gates/legacy firmware/32-bit sanitizers/alternate compilers/coverage
  percentages: not run by this worker. No firmware product-defect inference from
  host configuration. No hardware timing, DSP bandwidth, DMA/cache/ISR evidence.
- This is allocating/copying in-memory offline audio, not an allocation-free RT
  callback, arbitrary output transaction, concurrent/exactly-once adoption or
  total CPU/latency bound. Replacement-new live balance counts blocks, not malloc,
  pool bytes or OS exhaustion; unchanged malloc-backed observer retains its
  allocation-family detection limitation.
- No tuning/filter/effects/unison/samples/stereo/MPE/automation, alias suppression,
  media phase chase, patch inheritance, WAV/file/device delivery or UI adapter.
  **No audible official parity, historical-source parity, RT or hardware claim.
  Hardware-unverified; no flashing.**
