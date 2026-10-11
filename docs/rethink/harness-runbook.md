# Bounded Pi supervisor runbook

Implemented entry point: `scripts/rethink/supervisor.py`. `run` executes one bounded task; `batch` adds bounded serial scheduling under one shared lease and budget. T010–T012 passed offline validation, independent source review and a two-task live successor batch; this is not a durable daemon or proven overnight service. See [batch-t010.md](batch-t010.md) for exact accepted revisions, failures/repairs and evidence.

## What exists

- Python standard-library supervisor, process/event parser, trusted gate profiles and offline tests.
- Docker image with Pi 1.0.0, Node 24.21.0, Ubuntu 24.04, GCC/libstdc++ 14, multilib including i386 Linux UAPI headers, Python, CMake and Ninja. Preflight compiles and runs both 32- and 64-bit `<cerrno>`/`<print>` probes before model calls.
- Independent candidate clone, with no remote; avoids exposing a Git worktree's shared host metadata.
- Only candidate source and a scoped copy of the selected provider credential are mounted into the agent container. `.git` and supervisor context are mounted read-only, preventing worker-installed hooks/config from executing during host Git operations. The Docker socket, home directory and USB devices are not mounted.
- Separate read-only reviewer session, supervisor-owned gate copy, exact-revision fast-forward integration, persistent evidence and restart recovery.
- Token/request caps, optional reported-cost cap, deadlines, capped output and at most two repair attempts.

The image is a bootstrap environment, not an exact reproducible firmware toolchain. Pi and Node versions and Ubuntu digest are selected; apt/npm transitive resolutions are not fully locked. Every run records the resolved image ID. T001 owns the stronger baseline.

## Local checks (no model calls)

```sh
python scripts/rethink/check_plan.py
python -m unittest discover -s scripts/rethink -p 'test_*.py' -v
docker build -t deluge-agent:bootstrap -f scripts/rethink/Dockerfile scripts/rethink
python scripts/rethink/supervisor.py dry-run --task T009
```

Commit current changes before `dry-run` or `run`; the supervisor rejects dirty integration checkouts.

## Live commissioning

The user authorized kicking off the harness build. The first live workload is T009, a deliberately small environment/command-evidence task. T001 follows: full legacy tests, pinned dependencies and broader firmware-build evidence.

Use an explicitly selected configured provider/model, not placeholders:

```sh
python scripts/rethink/supervisor.py run --task T009 \
  --provider YOUR_PROVIDER --model YOUR_MODEL \
  --timeout 600 --gate-timeout 300 --max-requests 24 --max-tokens 350000 \
  --repairs 1 --integrate
```

This is an authorization to integrate an independently accepted exact candidate; omit `--integrate` to retain it for inspection. A reported USD cost cap can be added with `--max-cost`. When provider pricing is absent/zero, explicit token/request caps are the fallback; **this is not a guaranteed dollar spending limit**. Accounting is observable only when the provider emits it, so an in-flight response can exceed a threshold before termination.

Stored Pi auth is read from `PI_CODING_AGENT_DIR` or `~/.pi/agent/auth.json`. Only the selected provider entry is copied to a run-local credential directory. In batch mode the scoped directory is shared across its serial tasks for provider-refresh continuity. Pi sessions live separately in each disposable role container's `/tmp/pi-sessions`, not the credential mount. Copies and refreshed credentials are deleted after the invocation, including recovery; they are not written back into host auth. Refresh behavior across separate long-running batches remains uncommissioned. Do not commit transcripts; model/tool logs may themselves contain sensitive data.

On Linux, the container UID must have access to candidate/credential bind mounts. The bootstrap image uses UID 1001. This workstation's Windows Docker mounts were tested; arbitrary Linux ownership mapping is not automatically handled. Use an appropriately owned isolated workspace/user before live use there.

## Bounded serial batches

```sh
python scripts/rethink/supervisor.py batch \
  --provider YOUR_PROVIDER --model YOUR_MODEL --thinking medium \
  --max-tasks 4 --max-seconds 7200 \
  --max-tokens 4000000 --max-requests 80 --max-cost 10 \
  --timeout 1200 --gate-timeout 900 --repairs 1 --integrate
```

Batch mode requires `--integrate`; task/retry/seed overrides are forbidden. It revalidates the queue and selects the first supported ready task after each result. Dependencies require integrated evidence, and runtime blocked/interrupted/accepted tasks are not automatically retried. A safely blocked task with complete usage does not prevent unrelated ready tasks. Unsettled/missing telemetry, interruption, stale/dirty integration or inconsistent results stops the batch rather than pretending that work was free or accepted.

Token, request and reported-cost caps cover **all tasks, implementation, independent reviews and repairs** in one invocation. Each child receives the remaining caps. `--max-tasks` bounds attempts (including blocked ones). `--max-seconds` is a monotonic work deadline that clamps host Git/image inspection and container stages. Cleanup, bounded Git metadata reconciliation and uninterruptible host filesystem operations may outlast it; this is not a hard real-time termination guarantee. Pricing can remain unknown with token/request fallback; in-flight responses can exceed observable caps. There is no daily/global cap across invocations.

One lease spans the entire batch. Controllers and recovery also hold a native OS lock on persistent `.agent-runs/supervisor.guard`; never delete/rotate that file or its directory while either is active. This serializes recovery with new acquisition, including concurrent recovery processes. It is local cooperative ownership, not distributed fencing. Only the existing trusted executor can integrate; the parent then verifies the exact candidate HEAD and its original parent before dispatching another task. It never promotes `accepted` results or merges/rebases stale work. T011/T012 use a documentation-only `batch-commission` profile to exercise predecessor/successor context and independently review scheduler source; neither is a musical feature or permission to modify protected harness code.

A batch's `result.json` records ordered child runs, active child identity, shared observed usage, telemetry completeness, stop reason and limits. `state.json` records `latest_batch`; child result files and logs remain authoritative evidence. Ctrl-C stops without another repair/dispatch. Container removal must establish explicit absence; daemon/permission/timeout uncertainty and credential-deletion failures retain the exclusive lease in cleanup-required state. Model-stage intent and observed counters persist even if cleanup raises. On controller death, `recover` verifies named child containers are absent and deletes batch credentials before releasing ownership, marks unfinished work interrupted, and preserves finalized child evidence. Failed recovery leaves the lease intact; fix the environment and explicitly retry recovery, not a new worker. It records any unaccounted child receipt separately; it never guesses missing charges or resumes with the old budget. Start a **new explicitly bounded invocation** only after reconciling interrupted acceptance/integration. Do not equate a fresh invocation with a continuation of the old spending cap.

## Source-research invocation

After committing supervisor changes, launch T002 with the existing outside-repository manual files:

```sh
python scripts/rethink/supervisor.py run --task T002 \
  --research-dir PATH_TO_LOCAL_MANUAL_DIRECTORY \
  --provider YOUR_PROVIDER --model YOUR_MODEL \
  --timeout 1200 --gate-timeout 300 --max-requests 80 --max-tokens 2500000 \
  --repairs 1 --integrate
```

Expected names are `Deluge-Guidebook-4p0.{pdf,txt}` and `Deluge-Guidebook-4p1-OLED.{pdf,txt}`. The historical snapshot is extracted from `02b83d51`, not claimed to be an exact official release. The text extraction is an explicitly limited host-supplied reading aid; gesture diagrams still require separate confirmation. Research produces actionable fork contracts, not executable musical-test coverage.

## Portable value-model invocation

T003 is now eligible after accepted T001/T002. Launch detached as described below for long runs:

```sh
python scripts/rethink/supervisor.py run --task T003 \
  --provider YOUR_PROVIDER --model YOUR_MODEL \
  --timeout 1200 --gate-timeout 900 --max-requests 80 --max-tokens 4000000 \
  --repairs 1 --integrate
```

The first slice creates authored composition values and a real host test executable. It must not introduce UI, performance history, scheduling, devices, another test framework or legacy wiring merely to demonstrate a portable target. Its result ledger is `docs/rethink/core-t003.md`. Legacy regression, core model tests and future musical event traces remain separate evidence groups.

T004 uses the same independent native/32-bit core gate under profile `core-edit`, requiring `docs/rethink/core-t004.md`. Use the T003 command above with `--task T004`. Existing value-model tests must remain; review additionally challenges atomic multi-edit rejection, stale/wrong-clip undo/redo, head/tail semantics and effect isolation. Interaction recording fixtures are not hardware/UI integration.

T005 uses profile `core-play`, the same two-ABI boundary/build gate, and requires both `CoreTests` and a self-checking `CoreEditPlay` CTest entry. Its ledger is `docs/rethink/core-t005.md`; use the command above with `--task T005`. Reviewer checks partition-invariant traces/final state, finite gate ownership, sustain, stop/restart, time/cursor guards and rejection of unsupported conditions. Device timing, probability evaluation and active-edit publication are not silently included in this initial slice.

T006 uses `core-conditions`, requires `docs/rethink/core-t006.md`, and retains both CoreTests and CoreEditPlay in the two-ABI gate. Use the command above with `--task T006`. Source review compares evaluator and integration against P007–P009/P014, with particular attention to membership, draw/history priority, resets, deterministic ticket consumption, conditional sustain and partition/error atomicity. The T005 unsupported-condition tests must be deliberately migrated, not silently removed; Always/model/edit coverage remains. No physical RNG/device parity or running publication is implied.

T007 uses `core-cross-screen`, requires `docs/rethink/core-t007.md`, and retains both core test/demo registrations in the two-ABI gate. Use the command above with `--task T007`; for foreground execution ensure the outer tool deadline exceeds all configured stages/repairs (8100 seconds covers the current limits). Review verifies P006 capture/clip binding/modulo planning, stale preconditions, explicit identities, properties, atomic rejection and grouped undo. Persistence, physical UI, independent row loops and publication remain separately scoped.

## Active snapshot publication

T013 uses `core-publication` and the protected [P015 contract](publication-contract.md), copied into read-only `.agent-context/publication-policy.md` with its digest recorded. It requires fresh 64/32-bit CoreTests, unchanged CoreEditPlay and the additional self-checking CoreLiveEditPlay CTest entry; source review challenges runtime ownership/history/phase, boundary releases, aligned future onsets and immutable error/success inputs. `docs/rethink/core-t013.md` is the worker/result ledger. No resize/seek/mute/device/RT claim is included.

```sh
python scripts/rethink/supervisor.py batch \
  --provider YOUR_PROVIDER --model YOUR_MODEL --thinking medium \
  --max-tasks 1 --max-seconds 7200 --timeout 1200 --gate-timeout 900 \
  --max-requests 80 --max-tokens 4000000 --max-cost 10 --repairs 1 --integrate
```

Use an outer deadline longer than the whole work limit plus cleanup. At commissioning this selected the sole ready supported T013 task. T013 is now integrated and will not rerun; subsequent batch work requires an explicitly queued supported task. This does not authorize policy edits or flashing.

T013 passed on its first implementation/review in batch `20261011T001155Z-87902cad`, run `20261011T001155Z-f7805ab3`, exact candidate `be5325e3d1d1c979e2c4cfb17aa1e10aef847aa5`. Trusted fresh GCC14 Debug two-ABI gates each ran **87 tests / 5788 checks** and both self-checking demos (**3/3 CTest entries**); independent review accepted without findings. The batch stopped at one task after 885.344 seconds: 25 requests / 747,162 observed tokens / reported cost $0.3918152. The profile/harness suite passed 92 tests on Windows/Linux before launch. See [core-t013.md](core-t013.md) for actual ownership/policy/trace evidence and remaining hardware/RT limits.

## Bounded scheduling

T014 uses `core-bounded-play` and protected [P016](scheduling-limits-contract.md), copied to read-only `.agent-context/scheduling-limits-policy.md` with a recorded digest. The profile requires fresh two-ABI CoreTests plus CoreEditPlay, CoreLiveEditPlay and CoreBoundedPlay; held-out registration fixtures reject omission of any entry. T014 is now integrated and will not automatically rerun; the one-task batch command above remains the pattern for future explicitly queued supported tasks. Incremental event/sounding/due-tick caps must preserve error atomicity and condition/publication semantics; stop/restart/publication, allocation-free RT and external sink transactions are not certified by this slice.

T014 passed its first implementation/review in batch `20261011T010124Z-e31269c2`, run `20261011T010124Z-115c4629`, exact candidate `b578b687d991c99ac4c3bbbc47713663ba7d8897`. Trusted fresh two-ABI gates each ran **105 tests / 6201 checks and all three demos (4/4 CTest entries)**; read-only review accepted without findings. The batch stopped at one task after 1024.906 seconds: 28 requests / 818,410 observed tokens / reported cost $0.4270552. Profile preparation passed 93 Python tests on Windows/Linux. See [core-t014.md](core-t014.md) for error precedence, actual backpressure/retry evidence and limits.

## Prepared playback handoff

T015 uses `core-handoff` and protected [P017](handoff-contract.md), copied to read-only `.agent-context/handoff-policy.md` with a recorded digest. It requires CoreTests and all FOUR demos, including CoreHandoffPlay, in fresh two-ABI gates. T015 is now integrated and will not automatically rerun; the one-task batch pattern applies to future explicitly queued supported tasks. Private immutable preparation must reuse bounded scheduling; adoption must check complete authored/runtime values without mutation. The shell demo must make its particular refusal/acceptance atomic and nonthrowing, with allocation/construction before offer and nonthrowing ownership adoption afterwards. No arbitrary sink, concurrent/one-shot or device/RT guarantee follows.

T015 passed its first implementation/review in batch `20261011T014926Z-d5b0c8da`, task run `20261011T014926Z-dc331f85`, exact candidate `a9efa3b5b7c4f43de452764b33bc2f3052ca5a2e`. Trusted fresh two-ABI gates each ran **119 tests / 6895 checks and all four demos (5/5 CTest entries)**; read-only review accepted without findings. The batch stopped after one task in 1201.031 seconds: 34 requests / 1,164,483 observed tokens / reported cost $0.499526. Profile preparation passed 94 Python tests on Windows/Linux. [core-t015.md](core-t015.md) records actual refusal/retry/ownership/history evidence, worker development failures, and unverified fault-injection/device limits.

T016 uses `core-faults` and protected [P018](allocation-validation-contract.md), copied read-only to `.agent-context/allocation-policy.md` with its digest recorded. All SIX CTest entries are mandatory in fresh normal two-ABI builds, with actual 18-operation allocation report validation. Additional native 64-bit ASan/UBSan/LSan compile-graph/runtime checks and direct trusted binary executions follow real clean/UAF/overflow/leak compiler controls. The injector is confined to a separate pinned-CppUTest binary; no production allocator framework or changes to existing 119 tests/four demo sources. Review must challenge measured regions, every ordinal, state/balance/retry evidence, compatibility and selected-fixture limits. Operator sanitizer preflight passed in the existing image; initial isolated tmpfs lacked exec and was explicitly corrected before interpreting probe results. Do not disable sanitizers or leak detection to commission this profile.

T016 passed its first implementation/review in batch `20261011T023935Z-732ce8f1`, task `20261011T023935Z-37195f32`, exact candidate `86812aed35192efe14be1b5f404770fce1828413`. Trusted ordinary **6/6 CTest entries per ABI** and all six direct native sanitized binaries passed: unchanged CoreTests **119 / 6895**, isolated **2 / 1530**, four unchanged demos, 147 selected ordinal failures per configuration. Trusted controls: clean exit 0; actual UAF 23, overflow 1, leak 23 with expected diagnostics. Read-only review accepted without findings but did not rerun tests or see the raw controls in its truncated log; parent inspected the full raw stdout. Batch task-limit at 1298.063 seconds: 38 requests / 1,283,065 observed tokens / reported cost $0.5443556. Preparation passed 101 Python tests on both OSes. [core-t016.md](core-t016.md) records exact outputs, selected-fixture/malloc-backed-observer limitations and worker development failures. T016 is integrated, not automatically retried; new work must be explicitly scoped/queued.

T017 uses `core-reposition` and protected [P019](reposition-contract.md), copied read-only to `.agent-context/reposition-policy.md` with recorded digest. It extends rather than replaces T016 checks: all SEVEN CTest targets in ordinary fresh 64/32-bit, all seven direct native sanitized binaries with independent tool controls, and all 19 actual allocation reports including `reposition`. Held-out tests require every target and every old/new operation. Preserve original core/allocation tests and four demo sources. Scope is head-only forward reposition with separate explicit musical/physical clocks; late-note chasing/full historical seek, reverse/rows/media/device realization remain deferred. Use fresh bounded one-task launch; a longer per-role timeout may be explicitly selected for this cross-cutting musical slice without increasing global task/usage/work caps.

T017 passed first implementation/review in batch `20261011T032350Z-33e70bde`, task `20261011T032350Z-78315147`, exact candidate `84154e5ec021c6ebcaa7d2d2913d2489f8981954`. Trusted ordinary **7/7 targets per ABI**, seven direct native sanitized binaries and controls passed: **133 / 7208 core, isolated 3 / 1652**, five actual demos, 19 reports / 153 failures per configuration. Independent read-only review accepted without findings but did not rerun tests/re-inspect sources or see controls in its tail log; parent source/full-log checks are separately recorded. Batch task-limit after 1350.922 seconds, 40 requests / 1,582,905 observed tokens / reported cost $0.6033108. Explicit per-role timeout 1800 seconds; global caps unchanged. Preparation passed 103 Python tests on both OSes. [core-t017.md](core-t017.md) records exact evidence, worker failed/hung test fixtures and repaired new tests, source distinctions, head-only limits and cleanup. Integrated task will not auto-retry; next work requires a fresh protected scope/queue entry.

T018 `core-resumption` uses protected [P020](resumption-contract.md)/read-only resumption-policy.md: eight ordinary/direct sanitized targets and 20 reports. Accepted exact `bf7f046e`, fresh explicit run `20261011T050828Z-1d695ef0`: 142 / 7471 core, isolated 4 / 1910, 167 actual ordinal failures per configuration, independent review without findings. First run timed out in a broad bind-mount Git tool, no candidate/acceptance and incomplete agent receipt. All 25 priced responses were explicitly reconciled via source/event-order audit, not fake agent settlement; original evidence retained, clean unaccepted operator seed and NEW dispatch/budget used. Workers now avoid broad Git scanning; parent owns inspection. [Ledger](core-t018.md) records command/cleanup/accounting/source limits. User's continue-to-$100 campaign includes worker/reviewer reported usage only, not supervising API/hard billing; after failed/audited + settled retry $0.6859628 reported. Missing/unreconciled usage blocks further paid dispatch.

T019 `core-codec` requires protected [P021](codec-contract.md), copied read-only codec-policy.md/digest: canonical native Clip v1 bytes, nine actual normal/direct-sanitized targets, 22 reports including encode-clip/decode-clip. Preserve all prior test/demo/observer sources. Bounds and factory validation precede allocations; independent golden/malformed/truncation/mutation tests required. Pure native format only, not official import/physical storage durability. Select Ninja, sequential -j2 configurations and no worker broad Git scans.

T019 accepted exact `833d5ba9` after read-only review caught framework assertions inside NEW armed rejection scopes; repair moved assertions after disarm without weakening sweeps. Both receipts retained, repaired fresh gates/re-review accepted. Nine ordinary/direct sanitized targets,149/99746 core, isolated6/1982,22reports/170faults each. Batch `20261011T053527Z-a27e987e`, task `20261011T053527Z-73130517`,1576.922seconds,61requests/1,678,023tokens/reported$0.7932524. Campaign observed/reconciled $1.4792152. [core-t019.md](core-t019.md) records original/unaccepted/repair/trusted evidence separately.

T020/T021 profiles `core-sample-clock`/`core-synthesis` use protected P022/P023, readonly policy copies/digests via SCOPED_TASKS. Ten/eleven ordinary/direct sanitized targets and23/24 required reports preserve every prior target/case. Cmath is deliberately approved numeric-only standard support for sine DSP, not platform discovery. Strong rational clock avoids float/rounding drift; renderer explicitly allocates and checks finite sample/event/voice capacities, phase/envelope/identity semantics and golden/partition/retry evidence. One two-task serial batch may share the remaining campaign cap, exact successor parent and credential scope; no actual billing/RT/device guarantee. Operator preparation caught/fixed a prompt-edit SyntaxError before any paid dispatch; pycompile/offline gates must pass first.

Campaign checkpoint: T020 accepted exact1eb9e0c3 as first child of batch20261011T061510Z-3660c5de; second T021 remained unaccepted after source review found quadratic lookup/retirement despite passing gates. Explicit source repair kept P023 strict work contract, not policy relaxation. Fresh run20261011T070346Z-e151be80 then failed provider terminated/Connection error; zero reported failed-call usage is not zero-charge proof. Basic unauthenticated egress401/403/200 is not authenticated streaming recovery. Paid dispatch paused with known reported $2.8622404 plus unknown failed/supervising charges.

[core-t021-blocked.md](core-t021-blocked.md) records full failed/revised/provider receipts, retained clean operator seed20261011T071723Z-aa7f87b4 (112713f0), zero-model fresh trusted eleven-target gates (172tests/112038checks64,112040checks32;8allocationtests/2143checks;24reports/182faults) and NO acceptance/merge. All campaign containers/scoped copies/JSON lease absence verified, stable guard untouched. Resume requires working authenticated provider or explicit alternative AND failed-charge reconciliation/authorized conservative reserve; then explicitly requeue T021 from blocked to pending and launch a NEW bounded retry/seed/review against current exact parent. Do not forge settlement/billing, promote merely gated code, or replay old budgets. Campaign source/accounting journal .agent-runs/campaigns/continue-100.json; no publishing/flashing.

## Observe/recover

```sh
python scripts/rethink/supervisor.py status
python scripts/rethink/supervisor.py recover
```

Evidence lives under `.agent-runs/<run-id>/`: result.json, candidate workspace, per-attempt Pi stdout/stderr, implementation report, gate logs and review JSON. Queue task statuses express the tracked plan; runtime state.json records actual agent-run integration.

To retry a blocked task after fixing its cause, explicitly use `--task T009 --retry-blocked`. Add `--seed-run <recorded-run-id>` to reuse that blocked candidate's patch on the current integration HEAD. Seed identity, revision, clean state and patch application are checked; conflicting patches fail rather than overwriting new work.

For long tasks, launch the supervisor as a detached host process with stdout/stderr redirected into `.agent-runs/bootstrap/`, then poll status/logs. Its own per-stage deadlines still apply. An outer terminal/tool deadline can otherwise kill the supervisor before its configured stage deadline; Docker daemon containers can survive that client loss until explicit recovery. Do not mistake an orphaned container or dirty candidate for continuing supervised acceptance. Preserve partial patches and record explicit operator reconciliation before converting an interrupted candidate to a blocked retry seed; never promote it as accepted.

A live PID prevents recovery. An abandoned lease is recovered by removing named Docker containers, deleting copied credentials and marking the task interrupted. Candidate work is retained. Recovery never guesses that a partially completed integration is accepted: it records the actual HEAD for inspection.

A dirty/stale integration HEAD is blocked rather than auto-rebased. No destructive reset of the user's checkout. An accepted but unintegrated/interrupted task needs explicit operator reconciliation before rerun; automated promotion/reconciliation remains future work.

## Current limitations

- T009 commissioning, T001 baseline, T002 source research and T003 portable value-model, T004 reversible-edit, T005 forward-playback, T006 condition-evaluation and T007 captured-scope edit-planning have trusted profiles. T011/T012 additionally use the documentation-only `batch-commission` profile and may launch only inside a batch. Unsupported tasks are not launched.
- T003 requires standalone `src/core/` and `tests/core/` CMake targets and the existing pinned CppUTest framework. Trusted gates check core-only/approved-standard includes, ambient/legacy globals, change boundaries, and the actual compile-source graph; they rebuild and run registered `CoreTests` for both `-m64` and `-m32`. These checks catch architectural mistakes, not adversarial CMake obfuscation. Independent review must judge invariant coverage, immutable access/lifetimes and finite-versus-sustain semantics. Firmware integration and playback remain later tasks.
- T002 accepts `--research-dir` with the two known official PDFs and page-separated text files. The supervisor checks PDF identities, copies only named inputs and historical Git blobs into read-only `.agent-context/research/`, and hashes a manifest. Manuals remain untracked. The gate checks the manifest, eight scenario records, report/link structure and a documentation-only change boundary. These checks do **not** establish semantic truth; independent review must challenge the actual sources and chosen policies.
- `run` is single-task; `batch` is serial and whole-invocation bounded. No daily/global multi-invocation budget or durable service manager yet. Use an outer launcher deadline longer than the batch work deadline plus cleanup; detached launch reliability remains environment-dependent.
- Baseline gate requires host suite success and pinned CppSpec; QEMU/firmware/hardware claims remain separately evidenced, not automatically certified by that gate.
- Test deletion/skip and policy checks catch mistakes, not all adversarial test weakening.
- A read-only tool list is reinforced by a read-only reviewer source mount; reviewer still has provider network/auth access.
- Worker containers have network access for model/build dependency requests; no network allowlist/proxy credential substitution implemented.
- Host Git/supervisor and Docker daemon are trusted. No claim of a security-proof sandbox.
- Failures are retained/blocked; automatic retry of failed model/parse/timeout stages is intentionally not implemented. Repairs apply to gates/reviewer findings only.

## Bootstrap evidence

Offline tests exercise real fake-process pipes and real temporary Git repositories, including full synthetic implement → gates → review → fast-forward flow. Both Windows and Linux runs passed 43 tests at the first bootstrap check; the trusted-mount import regression brings the suite to 44 tests, including descendant termination, stale/dirty integration, policy tampering, usage accounting, malformed framing, zero-exit agent failures and interrupted-run recovery. Later additions should update actual counts, not preserve this number as an assumption.

The first live run (`20261010T012705Z-b51111b0`) was correctly blocked before review/integration by a trusted-checker import bug at the shallow `/trusted` mount. Its candidate is retained. Root resolution is now deferred to the standalone checker command, a regression test covers shallow imports, and the supervisor executes an actual mounted preflight before any model call. The failed run used 21 requests and 211,485 provider-reported tokens, with reported cost $0.1685188; this is provider telemetry, not a billing guarantee.

Live commissioning succeeded on retry (`20261010T013759Z-09de8af7`): implementation, mounted trusted gates and an independent read-only review accepted exact candidate `4841a207475a93294b774e8bd3a220a7f3331551`, which was fast-forwarded into `rethink/core-first`. It added baseline_environment.json and baseline-commission.md. The retry used 16 requests / 156,834 reported tokens / reported cost $0.1672936. Reviewer limitations and complete gate/process evidence remain in the ignored run directory.

The baseline workload T001 is now eligible. It must prove the actual legacy host suite and dependency pinning; commissioning only proved the environment probe and supervisor workflow.

The first T001 run (`20261010T014503Z-ba41f12c`) produced a pinned dependency and a worker-local 9/9 host result using an explicit asm-header shim. The independent gate correctly failed without that ephemeral shim; a subsequent repair exhausted the local 700,000-token cap (cache-read tokens count toward that cap). This was not an account-quota failure. The image now provisions `linux-libc-dev:i386`, the preflight checks actual 32-bit headers, and the baseline gate requires all nine legacy CTest entries rather than accepting an empty/reduced registration. An incomplete, untracked CMake workaround was preserved under that run's `partial-repair/` directory, not applied to the project. The recorded committed candidate is reused on retry with an explicit larger token allowance; no claim of accepted T001 behavior is made until independent gates and review finish.

T001 subsequently passed (`20261010T022228Z-4e8dcaeb`) at exact candidate `8ded7a7b04e000449ecfab34e00a2c4517ac6740`: independent gates compiled the host targets without a shim, verified all nine registrations and passed 9/9 CTest entries. Independent review accepted the candidate, which was fast-forwarded into `rethink/core-first`. Both CppSpec fetches are now revision/SHA256 pinned. See baseline-t001.md for the actual result ledger and remaining ARM/firmware/hardware gaps. The successful run used 17 requests, 247,751 reported tokens and reported cost $0.1741772.

During retry, raw Git patch preservation was corrected: Python strip()/Windows text newline conversion can corrupt trailing hunk context. A regression test now covers blank context and binary patch bytes. The harness suite has 47 passing tests on Windows and Linux. The earlier failed seed application performed no model calls.

T002 source research passed on retained-repair retry (`20261010T032603Z-9ccb9492`) at exact candidate `7aa42a72462bfdff7f45890dce078300b5266213`: trusted gates checked the input manifest/official PDF identities, contract schema, eight scenario records, links and documentation-only boundary; independent read-only source review accepted the interpretations and explicit fork policies. The successful retry used 23 requests / 594,514 reported tokens / reported cost $0.280052. Earlier interrupted work is separate retained evidence, so these figures are not the total T002 cost. The original review correctly required a separate conditional-drone multiplication policy. The repaired handoff rejects that enlargement atomically while preserving normal conditional-drone playback. Historical codec source is now directly available to the reviewer. See sequencing-research.md and sequencing-contracts.json; no musical code or execution coverage was introduced.

The source-research profile has held-out malformed scenario/citation/provenance fixtures and input-copy/tamper/page-marker tests. The current harness suite passed 54 tests on both Windows and Linux. The first T002 preflight attempt rejected an unrecognized numbered-page extraction before model calls; both numbered 338-page markers and form-feed extraction are now supported. A later outer foreground timeout interrupted supervision; recovery deleted credentials, preserved a partial patch and explicitly recorded an unaccepted retry seed. The successful retry used a detached bounded supervisor, not an unbounded worker.

T003 passed after one review repair (`20261010T063310Z-72a62c33`) at exact candidate `2e9e8e89698829923840f2b11d6d0f816983b4dd`. Independent fresh GCC14 Debug builds ran 21 core value tests / 403 checks in each of 64-bit and 32-bit ABIs, plus boundary/compile-source checks. The reviewer caught an integer concept/std::in_range mismatch that ordinary build tests had missed; the repair tightened supported types and added negative compile-time API tests. Read-only review accepted the result with one low test-hardening suggestion for temporary span owners. Total run telemetry: 50 requests / 1,378,890 tokens / reported cost $0.7654104. The harness suite passed 62 tests on Windows and Linux before launch. This is the first actual portable authored C++ target, not playback/firmware acceptance.

T004 passed on its first implementation/review (`20261010T073013Z-731bd164`) at exact candidate `755238e607a8d899dcba3a772e53192308e39891`. Trusted fresh GCC14 Debug builds ran 33 tests / 554 checks in each ABI, retaining all 21 value tests and adding 12 reversible-edit tests. Independent source review accepted atomic staging, explicit target preconditions, snapshot ownership and semantic undo/redo; no findings remained. Source/compile-boundary checks passed. The run used 23 requests / 522,909 reported tokens / reported cost $0.3385364. The harness suite passed 63 tests on Windows and Linux before launch. Fixture-only audition mapping, semantic ABA allowance, allocation costs, wrapped clamp, production history/publication and physical gestures are explicitly bounded in core-t004.md.

T005 passed on its first review (`20261010T082542Z-225e1d02`) at exact candidate `cda605a7b5920679856a2e2bcfd0eb809acb5a1e`. Fresh 64/32-bit GCC14 Debug gates each ran 46 tests / 1044 checks and CoreEditPlay's verified six-event trace (2/2 CTest entries). All 33 previous tests remain; 13 performance tests add partition/final-state equivalence, event pairing, sustain, cursor/overflow rejection and stop/restart. Independent review accepted with one low documentation finding about validation-before-Stopped precedence, now corrected. The run used 33 requests / 901,987 reported tokens / reported cost $0.4323708. The harness suite passed 65 tests on Windows and Linux before launch. Playback is Always-only, owns an immutable snapshot and has no bounded event-volume/RT/device guarantee; probability evaluation and running publication remain future work.

T006 passed on explicit retry (`20261010T195938Z-7db2a3cc`) at exact candidate `a4ede005f47896b1894acb2099256c64f8a16aec`. Trusted fresh 64/32-bit GCC14 Debug builds each ran 60 tests / 5168 checks and CoreEditPlay's unchanged self-checking trace (2/2 CTest entries); source review accepted the evaluator/player against P007–P009/P014, with one low future-onset test-description gap being hardened separately. The successful retry used 36 requests / 1,332,408 reported tokens / reported cost $0.5140704. The harness suite passed 66 tests on Windows and Linux before launch.

The initial detached T006 attempt (`20261010T195309Z-e1d06c8d`) received Docker SIGTERM after about eight seconds, before any source changes; exit 143, no settled agent result. Docker events confirm signal 15 but not the initiating party. It was blocked and credentials cleaned up, not accepted or auto-repaired. The retry stayed foreground with an outer 8100-second deadline exceeding the configured full bounded stage lifecycle, and completed normally. Thus detached launch durability is environment-dependent, not guaranteed by earlier successful runs. Earlier failed usage is separate telemetry, not included in the successful retry figures.

T007 passed its first review (`20261010T203132Z-de63ba11`) at exact candidate `3af38476c59dbd0875b81978c65cb5b8bfe95d9b`. Trusted fresh 64/32-bit GCC14 Debug gates each ran 70 tests / 5409 checks plus CoreEditPlay; all earlier test files remained unchanged. Source review accepted P006 capture, clip binding/resize normalization, modulo bounds, explicit identities, properties, snapshot preconditions and grouped undo. It suggested a mixed-pitch isolation fixture, being hardened separately. The run used 26 requests / 771,170 reported tokens / reported cost $0.4038744. The harness suite passed 67 tests on Windows and Linux before launch. Enabled sustain repetition, persistence/import, row loops, physical UI, history/publication and bounded RT capacity remain explicitly limited in core-t007.md.

T010–T012 commissioning completed in batch `20261010T230620Z-00e6f13e`: T011 integrated exact candidate `27b554ecd9090dc39a1f51f77da5b18ed3ddf202`, then T012 cloned that base and integrated `8bea99073191308ee09a02701ba5fe8d3983c219`. Both independent reviews accepted without findings. The batch stopped at its two-task limit after 507.375 seconds, with 34 requests / 766,948 observed tokens / reported cost $0.4929568. T012 received the correct remaining caps: 3,623,580 tokens / 63 requests / $9.762896 reported cost. Final protected-harness tests passed 91 cases on Windows and Linux. Two earlier blocked reviews caught accounting/cleanup and concurrent-recovery defects; repairs and separate usage are recorded in [batch-t010.md](batch-t010.md), not hidden in the successful totals. Normal container absence/credential cleanup was verified; live crash recovery and overnight durability are not claimed.

Hardware flashing remains disabled. Passing host/model/edit/performance/condition/planning tests or accepting source interpretations is not evidence of successful ARM firmware compilation or device behavior.
