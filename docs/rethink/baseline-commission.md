# T009: isolated commissioning evidence

Scope: refresh the existing container inventory, native C++23 `<print>` probe and planning checks only. T008 is marked integrated in the task queue. Trusted gates, independent read-only review and integration are supervisor-owned; this report does **not** assert T009 acceptance.

Checks were executed in `/workspace` at base revision `2b80db9f33fc3a5af81048c43554f85da5caa740`, with the two existing untracked deliverables present. Observed container time: `2026-10-10T01:39:39Z` (not independently verified wall time). Exact commands, statuses and evidence are in [baseline_environment.json](baseline_environment.json).

## Environment and executed checks

Ubuntu 24.04.5 LTS, x86_64 (64-bit pointers), WSL2 kernel `6.18.33.2-microsoft-standard-WSL2`; Python 3.12.3; GCC/libstdc++ 14.2.0 (`14.2.0-4ubuntu2~24.04.1`); CMake 3.28.3; Ninja 1.11.1; Pi 1.0.0 on Node v24.21.0. Use `/usr/bin/g++-14` and `/usr/bin/python3`: unversioned `g++`, `clang++` and `python` were not found. No tools were installed.

| Check | Status / exit | Coverage |
|---|---|---|
| Container/tool inventory commands in ledger | passed / 0 | Versions, paths, packages, architecture; OS release also read directly |
| `g++-14 -std=c++23 -Wall -Wextra -Werror "$probe_dir/print.cpp" -o "$probe_dir/print-probe"`, then execute | passed / compile 0, run 0 | Minimal `std::println` program printed `T009 C++23 <print> OK`; temporary files removed |
| `python scripts/rethink/check_plan.py` | blocked / 127 | `python` absent |
| `python -m unittest discover -s scripts/rethink -p 'test_*.py'` | blocked / 127 | `python` absent |
| `python3 scripts/rethink/check_plan.py` | passed / 0 | Plan consistency: 10 tasks, 14 scenario specifications |
| `python3 -m unittest discover -s scripts/rethink -p 'test_*.py'` | passed / 0 | 44 planning/supervisor fixture tests in 3.079s, `OK` |
| `command -v arm-none-eabi-g++ qemu-system-arm` | passed inventory / lookup 1 | Neither tool found; no ARM or QEMU baseline executed |

The known Windows GCC 13 library blocker is not reproduced by this small native GCC 14 probe; this is **not** a full UnitTests build result. Fixture acceptance/integration messages refer to temporary test repositories, not this candidate. No coverage instrumentation or musical behavior validation occurred.

## Historical supervisor issue

The earlier report of `/trusted/check_plan.py` failing at `Path(__file__).resolve().parents[2]` was a supervisor staging/import defect. The supervisor has since fixed it. It is historical context, **not this candidate's current gate result or blocker**. Worker-local checks do not substitute for trusted gates or independent review; those operations are not-run by this worker and their results must be supplied by the supervisor for the exact candidate.

## Deferred baseline and limitations

Full legacy host suite, 32-bit memory checks, QEMU/ARM numerical checks, and debug/release firmware builds are **not-run/unverified**. Multilib availability was not assessed. Physical-device baseline is **not-run/hardware-unverified**: no flashing, timing, DMA/cache, streaming, audio, MIDI/CV or display checks. These broader baselines belong to T001 or later work. No firmware, musical behavior, architecture, protected files or task queue were changed here.
