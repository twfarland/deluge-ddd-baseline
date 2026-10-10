# Core-first Deluge fork

Status: planning baseline on branch `rethink/core-first`. No replacement firmware exists yet.

This private fork prioritizes an elegant musical core and the original Deluge feature set before extensions. Upstream acceptance, maintaining every community feature, and keeping every intermediate firmware playable are **not** constraints. Testable behavior, honest evidence, and real hardware limits are constraints.

## Read in order

1. [Scope and community feature disposition](scope.md)
2. [Domain architecture and vocabulary](architecture.md)
3. [Manual-derived behavioral specification](behavior.md)
4. [Autonomous Pi development harness](agent-harness.md), [implemented supervisor runbook](harness-runbook.md)
5. [Roadmap and executable task queue](roadmap.md), [tasks.json](tasks.json)
6. [Source register](sources.md)
7. Earlier [codebase review](../dev/codebase_review.md)

The earlier review optimized for upstream-friendly incremental work. These documents supersede that strategy: build a parallel replacement core, use legacy code as an adapter/oracle, then delete superseded paths.

## Decisions already made

- Original **official 4.x** musical capabilities are the provisional target: the 4.1 OLED guidebook is the currently inspected primary UX source; classic-display details need the 4.0 guidebook.
- This is not a return to the first shipping Deluge. Official 4.x already includes substantial sequencing, sampling, synthesis, MPE, looping, automation and arrangement behavior.
- New code stays C++ with C/assembly at hardware boundaries. Python is retained for build/harness tooling. Initially use Pi subprocesses rather than adding an SDK/npm application.
- Community features are not carried into the replacement merely because they exist in this checkout. Community correctness fixes and useful infrastructure may be retained.
- Host composition/editing/performance tests are the first milestone, not a bootable hardware rewrite.
- The agent may make reversible design decisions without asking. Record uncertainties and proceed with an explicit provisional choice; do not invent source evidence.
- Automatic flashing, remote publishing, and exposing the host filesystem are not required for hands-off software development.

## Working layout (proposed, not created targets)

```text
src/core/                 composition, editing, performance; portable C++
src/audio/                patch/voice/rendering; explicit state and buffers
src/adapters/             legacy bridge, codecs, platform/device integration
tests/core/               host behavior/property/trace tests
 docs/rethink/            scope, decisions, evidence, task graph
.pi/prompts/              reusable agent role prompts
scripts/rethink/          deterministic planning/validation tooling
```

Do not relocate the legacy tree wholesale. Add meaningful new targets and migrate ownership, not just filenames.

## Current validation evidence

At checkout `2cd3091a`, six existing CppSpec CTest drivers passed on Windows/MinGW GCC 13.1. The full UnitTests build stopped because that local library lacks `<print>`; CI uses GCC 14. This is historical evidence.

The [T001 legacy baseline ledger](baseline-t001.md) records a fresh rerun at `e2f5bdee` with the existing immutable CppSpec pin: all nine existing host CTest entries passed with GCC/libstdc++ 14, including UnitTests and the two 32-bit targets. Both 32/64-bit `<cerrno>`/`<print>` probes passed. The pinned host environment now includes `linux-libc-dev:i386`; no header workaround was needed (the earlier workaround is historical evidence only). QEMU remains not-run; separate debug/release firmware configuration attempts were blocked by the missing DBT v22 toolchain, so compilation remains not-run. There is no coverage, timing, or physical-device baseline. Worker-local results are not supervisor acceptance.

The planning checker can be run without model access:

```sh
python scripts/rethink/check_plan.py
python -m unittest discover -s scripts/rethink -p 'test_*.py'
```

The first command checks planning consistency; the test command now also tests the bounded supervisor with fake processes and temporary Git repos. Neither validates firmware correctness. The supervisor is implemented for one task per invocation. Live commissioning T009 has passed independent review and integrated; full unattended batches remain a separate milestone. See the runbook for actual usage and limitations. Project prompts remain usable after Pi reload/trust.
