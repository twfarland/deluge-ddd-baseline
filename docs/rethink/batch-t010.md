# T010 — bounded serial batch scheduling

Status: implementation checkpoint; live commissioning and independent source review are pending. T010 is not yet marked integrated in the queue. T011/T012 are small documentation-only commissioning tasks, not harness-code authors or musical features.

## Design and reversible defaults

- `supervisor.py batch` serially reuses the existing exact-candidate implementation → trusted gates → independent read-only review → fast-forward executor. No second agent framework, daemon, command bus or automatic publishing/flashing.
- One exclusive supervisor lease spans every task. The parent checks each child's identity/base, clean integration HEAD and single original parent before another dispatch. Accepted-but-unintegrated work is not promoted.
- The queue is revalidated between tasks. Only supported ready profiles dispatch; dependencies require integration. Runtime blocked/interrupted/accepted work is not implicitly retried, and the attempted-ID set prevents same-batch spinning. A safely blocked task with complete usage permits unrelated work.
- Whole-invocation token/request/reported-cost budgets include implementations, reviews and repairs. Each child gets the remaining caps; attempts and monotonic work time have separate bounds. Missing/invalid or unsettled usage stops scheduling rather than becoming free work.
- The work deadline clamps container stages and host Git/image inspection. Bounded reconciliation/cleanup and filesystem operations can outlast it. Ctrl-C stops without another repair/task, including interruption during deterministic gates.
- Provider-scoped credentials persist only within one batch for refresh continuity. Sessions are container-local `/tmp/pi-sessions`, separate from the shared credential mount; review never automatically continues implementation context. Normal exit and explicit crash recovery delete batch credentials. Host auth is not overwritten.
- Recovery records observed HEAD, preserves finalized child evidence and marks unfinished work interrupted. It never infers acceptance, missing usage or an old budget's remaining capacity. A fresh bounded invocation and operator reconciliation are explicit.

## Commissioning contract

T011 writes `batch-t011.json` / `.md`; T012 depends on integrated T011 and writes its successor ledger. Read-only dispatch context contains batch ID, ordinal, base, ordered previous results and remaining caps. The trusted `batch-commission` profile checks exact copied context, predecessor/current-base consistency, check/limitation structure and a two-file documentation-only boundary. It does not certify scheduler semantics; a separate source reviewer must inspect the protected harness and challenge those claims.

Protected policy/scripts/queue remain worker-inaccessible for modification. Significant harness findings require an explicit operator patch and rerun, not a worker weakening its own gate.

## Evidence at preparation

- Planning checker: 12 tasks / 14 scenario specifications; not executable behavior coverage.
- At exact implementation checkpoint `4728520eac16fcdb53735c2a4d127d9beb4bfb3e`, Windows and isolated Linux each passed **85 Python tests**: `python -m unittest discover -s scripts/rethink -p 'test_*.py'`. Windows: 34.435 seconds; Linux: 8.093 seconds. Linux used the existing `deluge-agent:bootstrap` image `sha256:a41a19ac1a82e8319c8285d0461d2f34a27e0390ad9f7aad0522b46dc12ab73c`, no network, read-only source/root filesystem, disposable `/tmp`, 2 CPUs/4 GiB and dropped capabilities. Logs: `.agent-runs/bootstrap/batch-{windows,linux}-tests.log`. The first raw Git-Bash Docker command had path conversion on `/workspace`; setting `MSYS_NO_PATHCONV=1` corrected the launcher before Linux tests ran. No acceptance check was weakened.
- Real temporary Git and fake Pi pipelines exercise two-task dependency integration, exact parent/base chaining, remaining budgets, block/independent progress, caps, dirty integration, accepted-only rejection, expiry reconciliation, scoped credential continuity, ephemeral sessions and Ctrl-C during gates without repair/dispatch.
- Recovery fixtures distinguish incomplete integration from an already finalized integrated receipt, remove copied credentials, retain actual observed HEAD and never promote/resume.
- Held-out commissioning fixtures mutate IDs/base/ordinal/previous runs, remove predecessor evidence, alter check/limitation structure and attempt out-of-boundary changes.
- Existing musical sources/tests are unchanged by this harness checkpoint. Latest previously recorded core result remains 71 tests / 5450 checks per ABI plus CoreEditPlay; this checkpoint does not claim a fresh core/device run.

## First live attempt and protected-harness repair

Batch `20261010T224314Z-489cc2fb` attempted T011 (`20261010T224314Z-fcb788c8`) from `8452e18663b4574e41c446b7639eee31250494fc`. Trusted documentation gates passed at candidate `54e380b9282dd242b814123312bec7181c04ce0d`, but independent source review **blocked** it. Integration did not advance and T012 was not dispatched. Observed usage: 16 requests / 321,573 tokens / reported cost $0.2336692; this is separate from any later fresh-budget commissioning attempt.

The reviewer found (high) cleanup exceptions could bypass model-stage accounting and (medium) unchecked Docker removal could release the lease without established termination. These are protected operator-owned defects, not worker-doc failures. The candidate/review/logs remain retained and unaccepted.

The repair records model-stage intent before execution and captures all observed stream counters in `finally`, including exceptional cleanup. Stages record whether the wrapper actually returned; incomplete/omitted activity cannot pass a vacuous completeness check. Docker removal now verifies explicit absence, distinguishes already absent containers from daemon/permission/removal uncertainty, and retains the exclusive lease on uncertainty. Credential deletion is checked too, while the lease is still owned. Failed recovery cannot announce success or release ownership. A cleanup-required batch retains its active child identity for explicit verified recovery.

New injected timeout/daemon/present-container/deletion fixtures and a model-activity → failed-removal pipeline check observed accounting, no second dispatch, retained lease and failed-recovery preservation. At exact repair checkpoint `6a50b933c7f9ec586e91c4072190251d33c40aa0`, **90 tests passed on Windows (29.958 seconds) and isolated Linux (11.086 seconds)** using the same commands/image/isolation above. Logs: `.agent-runs/bootstrap/batch-repair-{windows,linux}-tests.log`. A real Docker already-absent check also verified the new inspection classification. Independent live re-review remains pending; the original 85-test evidence was not acceptance of this repair.

## Recovery ownership correction

Fresh-budget batch `20261010T225457Z-5414bbef` attempted T011 (`20261010T225457Z-59dd2a70`) from `5ad066badbe7efb3a2224730f1841c8492c58e6f`. Trusted gates passed candidate `b495261daf1b6e6b5d6989f0d39df1abaa9c97b6`, but independent review again **blocked** integration: concurrent recovery processes could both read a dead owner, and a late recoverer could unlink a new controller's lease. T012 was not dispatched. Separate observed usage: 18 requests / 401,269 tokens / reported cost $0.2497508. The earlier attempt remains separate evidence, not included here.

A persistent `supervisor.guard` file now holds a nonblocking native OS lock for the entire controller or recovery operation: Windows byte-range locking / Linux flock. Both paths acquire it before reading/removing the JSON lease. It is never unlinked or rotated, so lease-path reincarnation cannot admit a late recoverer. Kernel ownership releases on process exit; abandoned JSON metadata still requires explicit verified recovery. The regression uses a separate process denied recovery while the guard is held, denies new controller acquisition during recovery, then proves a later recoverer cannot remove a fresh controller's lease. This is local cooperative ownership, not distributed fencing/PID-reuse/power-loss proof. At exact ownership checkpoint `f90b55c393031570032dc386f06d0e18faf277f4`, **91 tests passed on Windows (31.728 seconds) and isolated Linux (13.720 seconds)**, including cross-process ownership contention and the earlier cleanup/accounting cases. Logs: `.agent-runs/bootstrap/batch-lock-{windows,linux}-tests.log`. Independent live re-review remains pending.

## Limits

Reported usage is not a hard billing guarantee. Unknown prices use explicit token/request fallback, and in-flight/unreported responses can exceed observable caps. No daily/global cap spans separate invocations. Crashed budget accounting may be incomplete even when an exact finalized child receipt is retained separately.

Docker/network/host Git remain trusted-boundary assumptions, not a security proof. There is no network allowlist, durable service manager, automatic overnight restart, host OAuth writeback, general launcher-durability guarantee or automatic interrupted-integration reconciliation. Long-term credential-refresh behavior across separate batches is uncommissioned.

ARM/QEMU, DBT firmware compilation and physical hardware/audio/UI remain blocked/not-run/unverified as previously recorded. This scheduler does not change musical feature coverage, real-time allocation/event-volume guarantees or hardware readiness.
