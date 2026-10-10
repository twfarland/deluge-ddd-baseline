# T001: legacy test/build baseline

Worker evidence only; trusted gates, review and integration remain supervisor-owned.
No task status or acceptance decision is made here. T009 is integrated in the task
queue; its [commissioning inventory](baseline_environment.json) is historical,
not evidence that these broader tests ran.

## Current rerun (no header workaround)

Executed from `/workspace` at revision
`e2f5bdee6b2b6c0ceed412be6a5db544ea90289b`, with the existing CppSpec
pins unchanged and no test-source/CMake changes. Observed container clock:
`2026-10-10T02:23:14Z` (not independently verified). Kernel, uid, compiler,
CMake, Ninja and all package versions in the historical inventory below were
unchanged. **`linux-libc-dev:i386` is now installed at `6.8.0-146.146`**, alongside
the same amd64 package. No worker package/service installation was performed.
This supplies the missing 32-bit Linux headers; no include shim or extra compiler
flags were used. A fresh `build-rethink-host` directory was configured.

Read `scripts/rethink/gates.py` for the trusted baseline profile; executed its
host configure/build/CTest commands directly, **not the supervisor gates**.
The worker's probe below checks the same `<print>`/`<cerrno>` and pointer-width
requirements for both architectures. Logs are ephemeral under
`/tmp/deluge-t001-rerun`; decisive results are recorded here.

| Exact command (from `/workspace`) | Status / exit | Evidence / target coverage |
|---|---|---|
| `g++-14 -m64 -std=c++23 -DBITS=64 /tmp/deluge-t001-rerun/probe.cpp -o /tmp/deluge-t001-rerun/probe-64` | passed / 0 | Both headers compile/link; 64-bit pointer assertion. |
| `/tmp/deluge-t001-rerun/probe-64` | passed / 0 | `cpp23-64-ok` |
| `g++-14 -m32 -std=c++23 -DBITS=32 /tmp/deluge-t001-rerun/probe.cpp -o /tmp/deluge-t001-rerun/probe-32` | passed / 0 | Both headers compile/link; 32-bit pointer assertion. |
| `/tmp/deluge-t001-rerun/probe-32` | passed / 0 | `cpp23-32-ok` |
| `cmake -S tests -B build-rethink-host -G Ninja -DCMAKE_C_COMPILER=gcc-14 -DCMAKE_CXX_COMPILER=g++-14` | passed / 0 | Fresh configure, no header workaround; ETL uses version.txt 20.39.4 after git-describe warning. |
| `cmake --build build-rethink-host -j 2` | passed / 0 | All default host targets built. |
| `ctest --test-dir build-rethink-host --show-only=json-v1` | passed / 0 | Exactly the nine entries listed below, no missing or duplicate names. |
| `ctest --test-dir build-rethink-host --no-tests=error --output-on-failure` | passed / 0 | 9/9 passed, 0 failed, 5.19s; MemoryManagerTests, SmallPointerTests, six spec drivers and UnitTests. |
| `command -v arm-linux-gnueabihf-gcc-14`; `command -v arm-linux-gnueabihf-g++-14`; `command -v qemu-arm` | inventory / 1 each | All absent; ARM/QEMU execution **not-run**. |
| `cmake -S . -B /tmp/deluge-t001-rerun/firmware-Debug -G 'Ninja Multi-Config' -DCMAKE_CONFIGURATION_TYPES=Debug` | blocked / 1 | Missing DBT v22 C/C++/ASM compilers at the historical paths below; compilation **not-run**. |
| `cmake -S . -B /tmp/deluge-t001-rerun/firmware-Release -G 'Ninja Multi-Config' -DCMAKE_CONFIGURATION_TYPES=Release` | blocked / 1 | Same missing compilers; compilation **not-run**. |

Python ELF-header inspection of `build-rethink-host/{32bit_unit_tests/MemoryManagerTests,32bit_unit_tests/SmallPointerTests,spec/all_specs,unit/UnitTests}`
completed (exit 0): each is ELF class 1, machine 3 (i386). The 64-bit probe is
**not** a separate 64-bit test-suite result. No coverage instrumentation,
optimized suite, interactive preview, or hardware execution was added. Earlier
direct unit-test counts below are retained as historical evidence, not rerun
counts. Supervisor gates/review/integration remain **not-run by this worker**.

## Historical revision and environment

Executed in `/workspace`, starting from clean revision
`62cfd143fca0386357dd0f77874a7c41a0cb0db6`. Test execution used that revision plus
only the CppSpec URL/hash edits in `tests/spec/CMakeLists.txt` and
`tests/qemu/spec/CMakeLists.txt`. Documentation was added afterwards. This is a
legacy community checkout baseline, **not verified official 4.x equivalence**.

Observed container clock: `2026-10-10T01:47:51Z` (not independently verified).
Ubuntu 24.04.5 LTS, x86_64, WSL2 kernel
`6.18.33.2-microsoft-standard-WSL2`, unprivileged uid 1001. Python 3.12.3 is
`/usr/bin/python3`; unversioned `python`, `gcc`, `g++`, `clang++` and `file` are
absent. No packages, services or system symlinks were installed. Build/download
artifacts are outside the checkout, in `/tmp/deluge-t001` (ephemeral).

Pinned observed host packages (Ubuntu Noble):

| Package | Version |
|---|---|
| gcc-14, g++-14, gcc-14-base | `14.2.0-4ubuntu2~24.04.1` |
| gcc-14-multilib, g++-14-multilib | `14.2.0-4ubuntu2~24.04.1` |
| libstdc++-14-dev, lib32stdc++-14-dev | `14.2.0-4ubuntu2~24.04.1` |
| lib32stdc++6, lib32gcc-s1 | `14.2.0-4ubuntu2~24.04.1` |
| libc6-dev, libc6-dev-i386 | `2.39-0ubuntu8.9` |
| linux-libc-dev | `6.8.0-146.146` |
| binutils | `2.42-4ubuntu2.10` |
| cmake | `3.28.3-1build7` (CMake 3.28.3) |
| ninja-build | `1.11.1-2` (Ninja 1.11.1) |

The host uses GCC 14's libstdc++, including **32-bit** C++23 `<print>`; selecting
`-std=c++23` alone with an older library does not fix the known GCC 13 blocker.
Linux `tests/CMakeLists.txt` applies `-m32 -Og -ggdb3` to the entire tree: this
baseline's CppSpec and UnitTests binaries are also 32-bit, not native 64-bit.
ELF headers were checked with Python: all four binaries have class 1 (ELF32),
machine 3 (i386). No separate 64-bit baseline is claimed.

## Dependency pin

Both CppSpec declarations now fetch immutable revision
`e469c35c9c3398eff5b6de390ae0998f25198fe1` from:

```text
https://codeload.github.com/toroidal-code/cppspec/tar.gz/e469c35c9c3398eff5b6de390ae0998f25198fe1
SHA256 035c1967b5187202ad5dd705c71d4d917535eb17bc277c0783a248d1e7f1588f
```

`git ls-remote https://github.com/toroidal-code/cppspec.git refs/heads/main`
returned that revision (exit 0).
`curl -fL https://codeload.github.com/toroidal-code/cppspec/tar.gz/e469c35c9c3398eff5b6de390ae0998f25198fe1 -o /tmp/deluge-t001/cppspec.tar.gz`
downloaded the archive (exit 0),
`sha256sum /tmp/deluge-t001/cppspec.tar.gz` produced the hash above (exit 0),
and the host CMake FetchContent download independently configured successfully
with `URL_HASH`. This is a pin of the then-observed main, not a release claim.
Keep the two declarations synchronized; a changed archive must fail verification,
not trigger removal of the hash. Existing CppUTest pin remains
`eccbc2190c672e598c1dd2bf5e4295f5ba27aad1`; ETL remains tag `20.39.4`.
The latter is not a content-hashed pin; full hermetic/offline dependency supply
is not established by this task.

## Historical executed result ledger

Commands below ran from `/workspace`; `B=/tmp/deluge-t001` abbreviates literal
paths in the commands. Each row describes the command's own result, not an
inferred test pass. Full temporary logs are under `B`; decisive output is
recorded here so the ledger remains useful after temporary files disappear.

| Check / exact command | Status / exit | Evidence / target coverage |
|---|---|---|
| `CC=/usr/bin/gcc-14 CXX=/usr/bin/g++-14 cmake -S tests -B /tmp/deluge-t001/host -G Ninja` | passed / 0 | All existing host targets configured; ETL warns that git describe is unavailable, then reads version.txt as 20.39.4. |
| `cmake --build /tmp/deluge-t001/host --parallel 2` (initial configuration) | blocked / 1 | `fatal error: asm/errno.h: No such file or directory`; multilib header search environment, not a product defect. No tests ran at this stage. |
| `mkdir -p /tmp/deluge-t001/multilib-include; ln -s /usr/include/x86_64-linux-gnu/asm /tmp/deluge-t001/multilib-include/asm` | passed / 0 | Process-local include shim, no system files modified. |
| `CC=/usr/bin/gcc-14 CXX=/usr/bin/g++-14 cmake -S tests -B /tmp/deluge-t001/host -G Ninja -DCMAKE_C_FLAGS='-isystem /tmp/deluge-t001/multilib-include' -DCMAKE_CXX_FLAGS='-isystem /tmp/deluge-t001/multilib-include'` | passed / 0 | Reconfigured all host targets with shim. |
| `cmake --build /tmp/deluge-t001/host --parallel 2` (with shim, first attempt) | blocked / no exit captured | Tool timeout at 180s after progress through 87/188 steps; not a compiler failure or pass. |
| `cmake --build /tmp/deluge-t001/host --parallel 2` (resume, with shim) | passed / 0 | Remaining 101 steps completed; builds MemoryManagerTests, SmallPointerTests, all_specs, UnitTests and both visual previews. |
| `ctest --test-dir /tmp/deluge-t001/host --output-on-failure --output-junit /tmp/deluge-t001/host-ctest.xml` | passed / 0 | 9/9 entries, 0 failed, 4.58s; complete existing CTest registration. |
| `/tmp/deluge-t001/host/32bit_unit_tests/MemoryManagerTests` | passed / 0 | 8 tests, 8179 checks, 0 ignored/filtered. Memory-manager mocks, not device memory validation. |
| `/tmp/deluge-t001/host/32bit_unit_tests/SmallPointerTests` | passed / 0 | 10 tests, 442 checks, 0 ignored/filtered. 32-bit containers/pointers. |
| `/tmp/deluge-t001/host/unit/UnitTests` | passed / 0 | 202 tests, 307565 checks in this run, 0 ignored/filtered; full legacy UnitTests target. |
| `g++-14 -m32 -std=c++23 -Wall -Wextra -Werror -isystem /tmp/deluge-t001/multilib-include /tmp/deluge-t001/print.cpp -o /tmp/deluge-t001/print-probe` | passed / 0 | Probe below compiles with 32-bit pointers and `<print>`. |
| `/tmp/deluge-t001/print-probe` | passed / 0 | `T001 C++23 <print> OK; pointer_bits=32` |
| `ctest --test-dir /tmp/deluge-t001/host -V` | passed / 0 | Repeat 9/9, 0 failed, 4.70s. UnitTests reports 202 tests / 307509 checks on this run; varying legacy check counts are not deterministic coverage metrics. |
| `command -v arm-linux-gnueabihf-gcc-14 arm-linux-gnueabihf-g++-14 qemu-arm` | inventory / 1 | All three absent; no QEMU test command executed. |
| `cmake -S . -B /tmp/deluge-t001/firmware-Debug -G 'Ninja Multi-Config' -DCMAKE_CONFIGURATION_TYPES=Debug` | blocked / 1 | DBT v22 Linux ARM C/C++/ASM compilers missing at path below. |
| `cmake -S . -B /tmp/deluge-t001/firmware-Release -G 'Ninja Multi-Config' -DCMAKE_CONFIGURATION_TYPES=Release` | blocked / 1 | Same missing DBT v22 compilers; separate configure attempt. |

CTest entries: `MemoryManagerTests`, `SmallPointerTests`, `object_pool_spec`,
`rainfall_spec`, `semver_spec`, `starfield_spec`, `string_spec`,
`tracking_allocator_spec`, `UnitTests`. The six spec entries execute through
`spec/all_specs`; passing them is not six exhaustive musical scenarios.
StarfieldPreview and RainfallPreview only compiled: their interactive visual
behavior was **not-run** (they intentionally register no tests).

Unavailable checks are recorded separately:

| Check | Status | Reason |
|---|---|---|
| ARMv7 QEMU numerical suite (`tests/qemu`) | **not-run**, no exit status | Neither ARM Linux GCC 14 cross compiler nor qemu-arm installed. Host pin validation does not prove ARM compilation. |
| Debug firmware compilation/link/artifact generation | **not-run**, no exit status | Configuration blocked; missing `/workspace/toolchain/v22/linux-x86_64/arm-none-eabi-gcc/bin/arm-none-eabi-gcc` and `arm-none-eabi-g++`. |
| Release firmware compilation/link/artifact generation | **not-run**, no exit status | Independently configured and blocked by same missing DBT v22 toolchain. |
| Coverage, sanitizers, optimized host suite | **not-run**, no exit status | No instrumentation or separate optimized host build attempted. |
| Physical hardware | **not-run / hardware-unverified** | No flashing; no timing, DMA/cache, ISR, SD streaming, audio, MIDI/CV or display measurement. |
| Supervisor gates/review/integration | **not-run by worker** | Supervisor-owned; this ledger is not acceptance. |

The shell command `file ...` exited 127; the subsequent Python ELF inspection
replaced it. Broad `git diff --check`/status commands timed out in this environment;
a scoped check with fsmonitor disabled completed with exit 0 for both CMake edits.
These are tooling observations, not product/test defects.

## Reproduce the host baseline

Use a disposable Ubuntu 24.04 amd64 environment with the exact package versions
above. They are version pins, **not an archived container image or apt snapshot**;
if a package version has aged out, report provisioning blocked or record a new
environment rather than silently labeling it this baseline. No privileged
provisioning was performed by this worker. Obtain GCC 14 multilib and the listed
libstdc++/glibc development packages through the environment's package manager.
Select versioned compiler paths explicitly, and leave existing tests enabled.

Also provision `linux-libc-dev:i386=6.8.0-146.146`. The historical workaround
above is retained only as evidence: **do not reproduce it** or patch tests/CMake
to compensate for missing container headers. Verify both architectures first.
Save the following as `/tmp/deluge-t001-rerun/probe.cpp` (the executed probe):

```cpp
#include <print>
#include <cerrno>
#ifndef BITS
#error BITS required
#endif
static_assert(sizeof(void*) * 8 == BITS);
int main() { std::println("cpp23-{}-ok", BITS); return EINVAL == 0; }
```

```sh
set -e
for bits in 64 32; do
  g++-14 -m${bits} -std=c++23 -DBITS=${bits} \
    /tmp/deluge-t001-rerun/probe.cpp -o /tmp/deluge-t001-rerun/probe-${bits}
  /tmp/deluge-t001-rerun/probe-${bits}
done
cmake -S tests -B build-rethink-host -G Ninja \
  -DCMAKE_C_COMPILER=gcc-14 -DCMAKE_CXX_COMPILER=g++-14
cmake --build build-rethink-host -j 2
ctest --test-dir build-rethink-host --show-only=json-v1
ctest --test-dir build-rethink-host --no-tests=error --output-on-failure
```

Use a fresh build directory without stale shim flags. Keep all nine CTest
entries enabled. Do not change `-m32` to make pointer tests pass on 64-bit pointers.

## Deferred ARM and firmware recipes (not executed successfully)

These are follow-up instructions, **not baseline results**. Keep outputs outside
the checkout. For QEMU, provision ARM Linux GCC/libstdc++ 14 (not bare-metal GCC)
and `qemu-arm`, record exact package versions and verify the cross `<print>`
capability before claiming a result. Package versions are **not pinned by an
executed ARM inventory here**. Use explicit emulator configuration to avoid
installing global binfmt services or a `/lib/ld-linux` symlink:

```sh
CC=arm-linux-gnueabihf-gcc-14 CXX=arm-linux-gnueabihf-g++-14 \
  cmake -S tests/qemu -B /tmp/deluge-t001/qemu -G Ninja \
  -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=arm \
  '-DCMAKE_CROSSCOMPILING_EMULATOR=qemu-arm;-L;/usr/arm-linux-gnueabihf'
cmake --build /tmp/deluge-t001/qemu --parallel 2
ctest --test-dir /tmp/deluge-t001/qemu --output-on-failure
```

This runs ARM Linux fixed-point specs (including the VFP comparison), not an
RZA1 board/peripheral simulation. `tests/qemu/spec/CMakeLists.txt` carries the
same immutable CppSpec archive/hash, but its ARM execution remains unverified.

Firmware requires the repository's **DBT toolchain v22**, as pinned by
`toolchain/REQUIRED_VERSION`, not the ARM Linux compiler. The existing download
URL is
`https://github.com/SynthstromAudible/dbt-toolchain/releases/download/v22/dbt-toolchain-22-linux-x86_64.tar.gz`.
No archive download/checksum or compiler version from that bundle was obtained
here: release-version pinning is not byte-level archive verification. Provision
and verify that archive in a disposable tool directory before a firmware rerun;
do not claim an unverified bundle hash. CMake expects this layout:

```text
$DBT_TOOLCHAIN_PATH/toolchain/v22/linux-x86_64/arm-none-eabi-gcc/bin/arm-none-eabi-g++
```

With that bundle present (and Python 3 available), a follow-up build can use:

```sh
set -e
export DBT_TOOLCHAIN_PATH=/path/to/disposable-dbt-root
for config in Debug Release; do
  cmake -S . -B "/tmp/deluge-t001/firmware-$config" -G 'Ninja Multi-Config' \
    -DCMAKE_CONFIGURATION_TYPES="$config"
  # Stop on configuration failure; do not record the following as run if blocked.
  cmake --build "/tmp/deluge-t001/firmware-$config" --config "$config" \
    --target deluge --parallel 2
done
```

Record each configure/build exit independently and hash resulting ELF/bin/hex
artifacts if successful. Do not invoke flashing, publishing or a DBT bootstrap
that mutates system services. Neither future firmware compile success nor the
host passes above certify hardware timing or official musical behavior.
