# T011 — first bounded-batch commissioning ledger

## Scope and identity

Documentation-only worker evidence; **not supervisor acceptance**. Read `AGENTS.md`, the rethink README/scope/architecture/behavior and task queue, `.agent-context/task.json`, `.agent-context/batch.json`, and all of `scripts/rethink/batch.py`, `supervisor.py`, `test_batch.py`. T011 depends on T009/T001, marked integrated in the queue. No harness, policy or core changes.

The matching JSON copies the readonly dispatch identity:

- Task: `T011`; batch: `20261010T230620Z-00e6f13e`; ordinal: **1**.
- Base and worker HEAD: `3e8fe6ae7b254eefe0e3b5e2d59ee2cfb8529896`.
- `previous_runs`: `[]` — no predecessor in this dispatch.
- Remaining **at dispatch**: 4,000,000 tokens, 80 requests, reported cost 10.0. These are supplied limits, not observed billing or current remaining budget.

T012 must inspect the committed T011 ledger in its own clone and reconcile its `previous_runs` and new base against the accepted predecessor. This worker does not claim that future integration, successor dispatch or reconciliation occurred.

## Executed worker checks

Environment: Linux `6.18.33.2-microsoft-standard-WSL2 x86_64`, Python 3.12.3 at `/usr/bin/python3`, Git 2.43.0, revision above plus these documentation deliverables. Initial `git status --short` was empty. No package installation.

| Exact command | Result / exit | Coverage or evidence |
|---|---|---|
| `python --version` | blocked / 127 | No `python` command; used existing `python3`. |
| `python3 --version; git --version; command -v python3` | passed / each 0 | Versions and interpreter path above. |
| `git rev-parse HEAD; git status --short; uname -srm` | passed / each 0 | Dispatch-base match, initially clean worker clone, kernel/architecture inventory; not host integration state. |
| `PYTHONDONTWRITEBYTECODE=1 python3 scripts/rethink/check_plan.py` | passed / 0 | 12 tasks, 14 scenario specifications; planning consistency only. |
| `PYTHONDONTWRITEBYTECODE=1 python3 -m unittest discover -s scripts/rethink -p 'test_batch.py'` | passed / 0 | 19 tests in 3.774s, `OK`; offline held-out fixtures only. |

The batch tests use temporary real Git repositories, fake task execution/Pi event streams, and mocked Docker/credential operations. Their internally invoked controllers are offline fixtures, **not nested live supervisors**. Expected blocked, simulated Docker timeout and KeyboardInterrupt diagnostics appeared during the successful suite. Fixture commits/fast-forwards affect temporary repositories, not this checkout. No live model/Docker call was launched by these tests.

Full Python discovery, core/C++ tests, QEMU, firmware and hardware: **not-run**. Hardware: **hardware-unverified**. No musical coverage added.

## Independent source inspection — live claims remain supervisor-owned

These are worker observations of the supplied implementation, not independent supervisor gate/review results or live passes.

- **Scheduling/dependencies** — `supervisor.select_task` combines integrated queue/runtime entries, checks dependencies and trusted profiles, skips blocked tasks without explicit retry and skips in-progress/interrupted states. `batch.run_batch` reloads queue/state serially and rejects selecting a task twice. Offline tests show blocked work does not spin or prevent unrelated ready work, and dependent work advances only after synthetic integration.
- **Shared caps** — `batch.remaining`, `exhausted` and `charge` subtract cumulative child totals from batch limits. Remaining caps are passed to each child; `execute` subtracts implementation/review usage across repairs. Missing/invalid child totals raise rather than becoming free work. Unreturned/unsettled model stages stop continuation; unknown reported cost is retained as `cost_known=false`. Unknown cost is not itself proof of zero charges or necessarily a dispatch stop. Deadline checks bound work; final metadata reconciliation and cleanup may exceed the deadline without starting a new stage. Fixture passes do not verify this live batch's usage.
- **Lease/exclusion** — `supervisor.control_lock` holds a stable OS guard while the exclusive lease record owns the batch. Children verify the batch lease identity instead of acquiring a second lease. Recovery takes the same guard and refuses a live recorded PID. Verified cleanup failure marks lease retention; tests exercise timeout, ambiguous Docker absence and credential deletion failures. These checks are not proof of this host's actual lease ownership or cross-host coordination.
- **Exact integration** — `execute` records an exact candidate, runs trusted gates and read-only review, checks candidate cleanliness/HEAD, and fast-forwards only from a clean unchanged base. `run_batch` additionally checks result task/batch/base and requires the integrated HEAD's parent to equal the preceding expected base. Accepted-only candidates are not promoted. Dirty integration stops without overwrite. Real-Git fake-Pi pipeline coverage does not mean T011 has been accepted or integrated.
- **Recovery** — active child identity is saved before execution can start a container or expose credentials. Container removal verifies absence rather than trusting `docker rm` alone. `recover_batch` cleans named resources, records interruption and observed HEAD, preserves finalized child evidence, and never automatically resumes, promotes or invents missing usage. An integration interrupted between fast-forward and final evidence requires operator reconciliation, not a guessed success. No live recovery was attempted.

## Remaining limits / handoff

1. **Reported usage and in-flight work:** local telemetry is not provider billing. A request already in flight can finish or be charged after termination; missing usage cannot be reconstructed from this clone. Stream caps are reactive, not a preauthorized hard billing barrier. `previous_runs=[]` and dispatch limits reveal neither current consumption nor eventual implementation/reviewer charges.
2. **Container/network boundary:** source drops capabilities, enables no-new-privileges and resource limits, uses an independent clone, mounts Git/context read-only and restricts reviewer tools. This reduces exposure but is not a security proof. Inspected arguments do not disable network or enforce egress allowlists; model stages receive provider credentials. Docker/runtime/kernel trust and credential misuse/exfiltration remain risks. No host credentials, Docker daemon or network were probed here.
3. **Launch/durability:** `atomic_json` fsyncs the temporary file then replaces the destination, but does not fsync the parent directory. Lease creation writes without an explicit fsync. Result/state updates are separate writes, not one transaction. Active-child bookkeeping improves recovery but does not establish power-loss-safe launch, SSH-disconnect survival, daemon supervision or reliable overnight operation. Missing/corrupt records and PID identity ambiguities still require operator attention; offline tests are not crash/power-loss fault injection.
4. **Supervisor-owned follow-through:** independent gates/review, exact integration, shared live caps, real lease/cleanup/recovery and T012 launch remain **not-run by this worker**. Only the supervisor can append acceptance evidence for the exact candidate and successor. No commit, publication, flash, nested live supervisor or harness repair was performed.
