# T012 — successor dispatch reconciliation

Documentation-only worker evidence, **not supervisor acceptance**. Matching machine ledger: [batch-t012.json](batch-t012.json). Read `AGENTS.md`, rethink README/scope/architecture/behavior, task queue and readonly task/batch context, all of `scripts/rethink/batch.py`, `supervisor.py`, `test_batch.py`, and both committed T011 ledgers. No harness, policy, core or predecessor changes.

## Exact predecessor and new base

- Task `T012`, batch `20261010T230620Z-00e6f13e`, ordinal **2**.
- Dispatch base and observed clone HEAD: `27b554ecd9090dc39a1f51f77da5b18ed3ddf202`.
- Context contains exactly one previous run: T011, run `20261010T230620Z-77465a6f`, reported **integrated**, base `3e8fe6ae7b254eefe0e3b5e2d59ee2cfb8529896`, head equal to the new base.
- Observed `HEAD^` is that predecessor base. Both `docs/rethink/batch-t011.json` and `.md` exist as committed ordinary files at HEAD. JSON blob: `20756eb8efeec85ef67d4e6fcb9d6847598a6444`; Markdown blob: `dbf21b12d6c6e81ddd08d1cf307b14ac3fbfe3fe`.
- T011 ledger records the same batch, ordinal 1, that older base, and no previous runs. Its statement that it could not see future integration remains historically accurate; the successor now has the committed ledger and supplied predecessor result summary. No retroactive rewrite is needed.

Thus the **worker clone** corroborates exact base/head/parent linkage and predecessor ledger availability. The supplied context reports integration; it does not expose T011's live gates, review decision, host branch, lease or full runtime results. No independent host acceptance is inferred from local Git. The queue still marks T011/T012 pending; source selection combines runtime and queue integration state, but this worker does not inspect that host state or change the queue. T012 depends on T011; acceptance of this exact successor is still the supervisor's independent read-only review responsibility.

## Shared dispatch budget

| Unit | T011 dispatch | Reported completed T011 usage | T012 dispatch remainder |
|---|---:|---:|---:|
| Tokens | 4,000,000 | 376,420 | 3,623,580 |
| Requests | 80 | 17 | 63 |
| Reported cost | 10.0 | 0.237104 | 9.762896 |

Each subtraction reconciles exactly at the displayed precision. This is **context arithmetic**, not a live budget pass or billing audit. The snapshot predates this implementation and subsequent review; it cannot show their consumption or in-flight charges.

## Executed checks

Environment: Linux `6.18.33.2-microsoft-standard-WSL2 x86_64`, Python 3.12.3 (`/usr/bin/python3`), Git 2.43.0. Revision: the new base above, plus these two documentation deliverables. Initial status was clean. No installation.

| Exact command / inspection | Status / exit | Evidence and coverage |
|---|---|---|
| `python --version` | blocked / 127 | Command absent; existing `python3` used. |
| `python3 --version; git --version; command -v python3` | passed / each 0 | Versions/path above. |
| `git status --short; git rev-parse HEAD; uname -srm` | passed / each 0 | Empty initial status, matching base, platform inventory. |
| `git rev-parse HEAD HEAD^; git ls-tree HEAD docs/rethink/batch-t011.json docs/rethink/batch-t011.md` | passed / each 0 | Exact predecessor linkage and committed blobs above; both ledger contents read. |
| Ledger/context budget subtraction | passed / document arithmetic | Values in the budget table agree; not runtime measurement. |
| `PYTHONDONTWRITEBYTECODE=1 python3 scripts/rethink/check_plan.py` | passed / 0 | 12 tasks, 14 scenario specifications; planning only. |
| `PYTHONDONTWRITEBYTECODE=1 python3 -m unittest discover -s scripts/rethink -p 'test_batch.py'` | passed / 0 | 19 tests in 3.445s, `OK`; offline batch fixtures only. |
| Live supervisor gates/review/integration/budget/lease/recovery | not-run by worker | Supervisor-owned; no acceptance claim. |

The tests use temporary real Git repos and fake Pi/task/Docker/credential operations. Fixture controllers, commits, simulated timeout/KeyboardInterrupt and recovery output do not constitute nested **live** supervisors or live failures. No model or Docker operation was launched by the test suite. Full Python discovery, C++ core, firmware, QEMU and hardware: **not-run**; hardware **hardware-unverified**. No musical coverage added.

## Source observations and remaining limits

These observations agree with the earlier T011 inspection; they are not live commissioning passes:

- **Serial scheduling and integration — supervisor-owned:** `run_batch` reloads queue/state, rejects repeat selection, checks task/batch/base identity and requires integrated HEAD's parent to equal the preceding expected base. `execute` gates/reviews an exact candidate and fast-forwards only from an unchanged clean base. Accepted-only candidates are not promoted; blocked work does not unlock dependent work. Offline fixtures exercise these paths, not the actual host integration for T012.
- **Usage/budget — supervisor-owned:** cumulative totals reduce child caps; missing/invalid totals fail closed, and unreturned/unsettled stages stop continuation. Unknown cost remains marked unknown, not necessarily a dispatch stop. Stream caps are reactive: already in-flight requests may complete or incur charges after termination. Reported cost is not provider billing, and missing usage cannot be reconstructed from this clone. Bounded final reconciliation/cleanup can outlast the work deadline without authorizing another stage.
- **Lease/recovery — supervisor-owned:** a stable OS guard serializes controllers/recovery; the batch owns an exclusive lease and children verify its identity. Cleanup requires verified container absence and retains ownership on uncertainty. Recovery preserves finalized child evidence and records interruption, never automatically resumes/promotes or guesses missing usage. This worker cannot verify the live lease, container cleanup or crash recovery. Interrupted integration, corrupt/missing records or PID identity ambiguities need operator reconciliation and explicit new budget.
- **Container/network:** independent clones, read-only Git/context mounts, capability drops, no-new-privileges and resource limits reduce exposure, not prove a sandbox secure. Source arguments do not disable network or enforce egress allowlists; model stages receive provider credentials. Kernel/runtime trust and credential misuse/exfiltration remain limits. No Docker, network or credential probing was performed.
- **Launch durability:** active-child identity is saved before container/auth exposure. `atomic_json` fsyncs a temporary file then replaces it, without parent-directory fsync; lease writing has no explicit fsync. State/result writes are separate, not transactional. These measures improve bookkeeping but do not prove power-loss safety, detached-launch/SSH-disconnect survival or reliable overnight/daemon operation. Offline fixtures are not power-loss fault injection.

Only the two T012 ledgers were authored. No commit, publish, flash, nested live controller, service installation or harness/policy/core repair was performed. Supervisor gates, independent review and integration remain pending from this worker's perspective.
