# Private core-first Deluge fork

Read `docs/rethink/README.md`, scope.md, architecture.md and the relevant task/scenario before architectural work. The private-fork plan supersedes the upstream-oriented recommendations in `docs/dev/codebase_review.md`.

## Mandate

Aggressive DDD-led redesign is authorized. Intermediate firmware may be incomplete. Prioritize original official 4.x musical behavior, maintainability, explicit state, narrow boundaries, strong types and deterministic tests. Community feature parity and upstream acceptance are non-goals. Do not ask for routine approval; choose a reversible default, document it and proceed.

Keep authored composition, runtime performance and device realization separate. Build a parallel host-testable core; do not rename/split legacy files and call that architecture. ModelStack/global service access must not enter new core targets. No new language/framework/test framework without a demonstrated need.

## Behavior/evidence

The official manual is a versioned behavioral source, not infallible or fully read. Current community documentation is not automatically original behavior. Cite sections/pages and label inferred decisions. Include drone sustain, correlated probability and captured cross-screen intervals in the domain model. Do not invent exact official source provenance.

Tests must be executed, not just written. Report exact commands, exit status, target coverage, environment and revision. Distinguish pass/fail/not-run/blocked/hardware-unverified. Never downgrade acceptance or remove tests merely to make gates pass. Known Windows GCC 13 `<print>` blocker is not a product defect; use an appropriate C++23 library.

## Work contract

- One coherent task per worker/worktree. Read dependencies/acceptance in `docs/rethink/tasks.json`.
- Keep source license notices. No publishing/pushing or automatic hardware flashing.
- Don't overwrite another worker's changes or use destructive Git commands on the integration checkout.
- Use existing C++/C/assembly and Python tooling; prefer deterministic checks to extra LLM calls.
- No UI/filesystem/device/time/RNG discovery in domain calculations. Supply explicit inputs.
- Respect real-time buffer, memory placement, DMA/cache and ISR constraints in adapters; host tests do not prove hardware timing.
- Update relevant docs/decisions when changing contracts. Uncertainty should produce a documented experiment, not endless speculation.
- Autonomous process isolation must protect host files/credentials; cwd/project trust is not a sandbox.

Planning checks: `python scripts/rethink/check_plan.py` and `python -m unittest discover -s scripts/rethink -p 'test_*.py'`. These do not validate firmware.
