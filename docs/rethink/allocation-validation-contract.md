# P018 — selected allocation-failure and sanitizer validation

Normative reversible host validation policy for T016, not a new musical/runtime policy. Preserve P015/P016/P017, all 119 existing tests and FOUR existing demo sources unchanged. No production allocator/callback/ownership framework, language or third test framework. Only repair core code if a reproduced defect requires it; explain the defect and preserve accepted behavior.

## Deterministic isolated allocation failures

Add **CoreAllocationTests**, a separate executable/CTest entry using the same pinned CppUTest and existing core library. Keep the existing CoreTests and demos unaffected. The existing CppUTest memory-leak macro/override disabling remains: use a narrowly test-only allocation replacement in the new binary, never linked into production/other test binaries. Inspect the pinned framework's actual allocator configuration before implementing; do not assume its allocators intercept std::vector.

Use a single-threaded RAII arming scope with no allocating bookkeeping. Count real standard C++ allocations during the operation/owned result materialization. A selected positive 1-based allocation ordinal fails deterministically with std::bad_alloc; counting-only and disarmed modes are explicit. Restore/disarm on every exception path. Implement the necessary matching delete forms and disclose allocation families; do not replace malloc with a header/padded arena that hides ordinary ASan object boundaries. Aligned allocation, if implemented, must have correct matching deallocation and documented padding limitations. No source/private-state hooks or interception in core.

Before each measured call, create fresh legal inputs and complete before snapshots with injection OFF. No assertion/framework logging, input setup or unrelated test-side inspection-copy allocation inside the measured region (the required owned-inspection APIs themselves are measured operations). Retain actual operation output as necessary; output ownership materialization is part of the tested call protocol, not an arbitrary framework allocation. Assertions and diagnostics run disarmed. Self-test the observer with a real allocation and definite failure, exception-safe disarming and matching cleanup; otherwise zero-allocation/sham interception must not pass.

For each selected fixture, first measure a successful control with M > 0 observed allocations, then rerun fresh identical inputs with each ordinal 1..M failing. Every ordinal must actually trigger std::bad_alloc, leave complete caller inputs unchanged, expose no partial returned value/consumption, and leave no additional live replacement-new blocks once failed intermediates unwind. Finish with a fail-at-M+1 sentinel that completes successfully, does not hit failure and matches the successful control's complete output/effects. Do not pin M, guess a fixed sweep ceiling, skip a failing ordinal, or only fail the first allocation. Per-fixture counts can differ between ABIs/configurations.

Required operation labels (at least one meaningful allocating fixture each):

`clip-create edit-notes undo redo repeat-plan conditions activate schedule bounded-schedule stop restart publish prepare prepared-copy adopt snapshot state batch`

Cover authored Clip construction, atomic editing/history, captured repeated planning, conditions, activation, unbounded and bounded scheduling, release-producing stop/restart/publication, bounded preparation, immutable plan copy, checked adoption and owned Clip/player/plan inspection. Legal fixtures must exercise nonempty sound/history/pending state and actual scripted probabilities where applicable; scheduling/preparation must do private work/draws before some injected failures. Compare complete authored values, runtime/history/pending/sounding values, immutable tickets/external offset (if supplied), and plan before/batch/consumption as applicable, not just cursor/event count. Failed mutable operations must be immediately retryable with exact control-equivalent results. Nonmutating APIs must leave original owned inputs intact on success too. No arbitrary runtime constructors/private mutation to manufacture states. Existing full musical fixtures remain independent regression evidence.

After disarmed assertions, print one JSON line per required fixture:

`ALLOCATION_SWEEP {"operation":"prepare","allocations":M,"failures":M,"unchanged":true,"balanced":true,"sentinel":true}`

These fields describe actual executed assertions; do not print a canned matrix. One report per operation label, no duplicates. Explain exactly what replacement-new balance does/does not observe; it is not proof about arbitrary malloc, third-party pools or all program memory. The selected corpus exhausts observed allocation ordinals of those particular successful calls, not all paths/inputs, OS exhaustion, concurrent failure or a coverage percentage.

## Trusted sanitizer validation

`core-faults` requires all SIX CTest entries in fresh ordinary GCC14 Debug 64/32-bit builds: CoreTests, the four demos, CoreAllocationTests. Trusted code validates actual allocation sweep reports from both CTest logs, including positive observed M, every failure and preservation/balance/sentinel evidence.

Additionally build all targets fresh in native **64-bit** GCC14 Debug with `-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer` and required link flags. Validate actual compile source graph/flags and linked ASan/UBSan runtimes. Run all six actual binaries directly with trusted ASAN_OPTIONS=detect_leaks=1:halt_on_error=1, UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1, LSAN_OPTIONS=exitcode=23. Direct commands avoid candidate CTest environment overrides. No suppression files, disabling sanitizer attributes/options, tolerated diagnostics, skipped tests, leak-detection disable or weakened allocator-hook compatibility. If tooling exposes a genuine environment/framework blocker, report blocked and fix commissioning separately rather than forge/relax evidence.

Trusted compiler/runtime controls must first run a clean allocation/free program successfully and reject actual heap-use-after-free, signed-overflow and unreachable-leak probes with their specific diagnostics/nonzero exits. This establishes enabled tools for this environment, not exhaustive detection. The operator commissioned GCC14 in the existing image: clean control exit 0; ASan UAF/UBSan overflow/LSan leak each exit 1 with expected diagnostics. Initial isolated launcher lacked tmpfs exec (exit 126); explicitly executable ephemeral tmpfs corrected the launcher, not the checks. Logs: `.agent-runs/bootstrap/sanitizer-preflight.log` (final), source `sanitizer-probe.cpp`. Trusted gates repeat independently and require results, not this assertion.

Worker evidence must record commands, base revision, observed operation counts, development failures, exact ordinary/sanitized results and limitations in `docs/rethink/core-t016.md`. Supervisor gates/review/integration stay pending until independently established. Read-only review must challenge interception coverage, failure ordinals, complete comparisons/retry, RAII cleanup, actual measured region, live balance, allocator ASan compatibility and no suppression/old-test weakening.

## Limits

No allocation-free RT or measured timing/CPU/memory/DMA/cache/ISR/physical audio/firmware proof. No arbitrary sink transaction, globally one-shot plan, concurrent allocation control, crash durability, allocator exhaustion model or exhaustive branch/coverage guarantee. Sanitizers and selected fault sweeps strengthen host evidence only. 32-bit sanitizers, alternate compilers, ARM/QEMU/firmware/hardware remain not-run unless separately commissioned. Publishing/flashing remain prohibited.
