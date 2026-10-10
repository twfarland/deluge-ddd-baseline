# Mostly hands-off Pi harness

Status: bounded single-task and serial-batch supervision accepted after offline fixtures, independent source review and T011/T012 live successor commissioning. See [harness-runbook.md](harness-runbook.md) and [batch-t010.md](batch-t010.md) for actual commands, exact revisions, failures/repairs and limits. This establishes bounded serial operation, not durable overnight availability. Hardware flashing is disabled.

## Choose the smallest mechanism

Pi 1.0.0 supports one-shot print/JSON modes, RPC, and a TypeScript SDK. Use **Python supervising Pi subprocesses in JSON mode** initially: Python already exists in DBT and we need process isolation, deadlines, Git worktrees and build orchestration. No new npm application, MCP server, vector database, LangChain or elaborate agent framework.

Use the SDK only if in-process custom tools or persistent session control genuinely simplify the supervisor. It is not required to run a team: independent Pi processes are independent sessions. Use RPC later if steering/abort during a run is needed.

## Team roles

- **Planner:** chooses one ready task and acceptance criteria. Periodic, not invoked for every edit.
- **Behavior researcher:** reads official docs/source and resolves scenario semantics; read-only tools.
- **Implementer:** owns a task worktree and all file mutation in it.
- **Reviewer:** separate context/process, source/tests/diff access, read-only tools (`read,grep,find,ls`); no bash escape hatch.
- **Deterministic supervisor:** runs checks, records evidence, enforces scheduling/budgets and integrates accepted commits. Not an LLM.

Parallelize research and independent leaf tasks. Only one worker mutates a particular worktree; only the supervisor updates the integration branch. Serialize tasks sharing schemas, CMake or architecture contracts. Distinct contexts are not guaranteed independent judgment: reviewer should receive acceptance/source evidence, not simply the author's reassuring summary.

## Durable state

```text
tracked:
  AGENTS.md                       stable project contract
  docs/rethink/tasks.json          task dependencies/acceptance
  docs/rethink/*.md                decisions/scope/behavior evidence
  .pi/prompts/*.md                 role prompts

ignored/external:
  .agent-runs/<run>/<task>/        JSONL events, stderr, reports, gate logs
  external worktrees              task branches, isolated build directories
  provisioned cache               pinned toolchains and dependencies
```

Tasks are small architectural increments with an end condition, not an endless instruction to improve elegance. Durable queue/state is authoritative across crashes; a chat transcript is supporting evidence. A runtime record identifies task, base SHA, head SHA, attempt, toolchain, hashes of acceptance/gate definitions, check commands, statuses and artifacts.

Task lifecycle: `pending → ready → running → validating → reviewing → accepted → integrated`; failure goes to bounded `retry` or `blocked`. Persist transitions atomically. Record actual statuses, not the desired state from a model response.

## Loop

1. Verify clean integration branch and pinned environment. Validate queue and budgets.
2. Select ready task with dependencies integrated and acquire lease. Create task branch/workspace from integration HEAD. The bootstrap uses an independent clone rather than a worktree so shared host Git metadata need not be mounted into the container.
3. Build a bounded prompt containing task, scope/architecture references, relevant scenarios and exact gate contract. Fresh session per task/attempt unless there is a specific benefit to continuing.
4. Run implementation Pi process with deadline and streaming event capture.
5. Inspect actual Git diff, execute checks independently, record exit codes and artifacts against exact HEAD. A passing old build directory is not evidence for the new revision.
6. Run reviewer with source/diff and acceptance evidence. Require a structured review with findings and `accept`, `revise` or `blocked`; parse/validate it, do not grep for “looks good”.
7. Allow at most two repair attempts with diagnostics. Reject attempts that remove/skip tests or weaken acceptance without a recorded scope decision and independent review.
8. Integrate only the exact independently validated single-parent candidate by fast-forward from its original base. If integration moved or became dirty, stop rather than auto-rebase, merge or reset. A changed/reconciled candidate must be explicitly revalidated.
9. Update task state and summary. In batch mode re-read dependencies and dispatch the next supported ready task with remaining shared caps. Safely blocked tasks with complete usage do not spin or stall unrelated work. Missing/unsettled usage, interruption or integration inconsistency stops the batch. Recovery preserves evidence; a fresh budget/reconciliation is explicit, not automatic.

Disputed design decisions should favor simplicity and the selected original behavior, record an ADR and validating experiment, then proceed. Do not stall on speculative architecture perfection.

## Pi invocation contract

Example **manual one-shot** implementation invocation after project trust/reload:

```sh
pi --approve --no-extensions --no-skills --no-themes \
  --tools read,bash,edit,write --mode json \
  --session-dir .agent-runs/manual/sessions \
  '/core-implement T001' > .agent-runs/manual/events.jsonl
```

Create output directories first. Select an explicit provider/model in the supervisor config before unattended use; do not hardcode this workstation's model. The prompt template is discovered under `.pi/prompts`; no discovered executable extensions are needed.

For review, use `/core-review T001` and `--tools read,grep,find,ls` in a separate session. It can report structured findings in the final text; the supervisor must validate and store them. It does not need write access to produce a review.

Important Pi 1.0.0 semantics verified in installed documentation:

- JSON mode is JSONL **events**, not a JSON-schema-constrained final answer.
- JSON mode can exit zero for a failed/aborted assistant; inspect finalized assistant `message_end` stop reasons and errors.
- `agent_end` is not final; recovery/retries can follow. Wait for `agent_settled` and process completion.
- Consume stdout continuously, split only on LF (strip CR); drain stderr as well. Tool logs can be large.
- Capture `message_end` as authoritative; streaming usage is cumulative per response, not additive at every delta.
- Project resources require trust; `--approve` is explicit for known local prompts. Trust is **not a sandbox**.
- Pi's built-in agent retry/compaction is separate from supervisor attempts. Count both toward wall-time/usage limits.

Before implementation, read installed json.md/message-types.md/session-format.md for event and usage parsing; RPC docs if choosing RPC. Mock the wire contract in supervisor tests. Do not assume a zero process exit or final assistant claim means a task passed.

## Gates and evidence

Fast task gates: compile portable target, relevant behavior/property tests, boundary/include rules, formatting/static diagnostics. Broader integration gates: existing host suite, 32-bit allocator, ARM numerical checks, firmware debug/release build and image/section-size comparison when integration touches hardware.

Physical timing/SD/DMA gates are `not-run` until measured, never simulated by a successful host build. Hardware absence should not block all host milestones.

The supervisor owns gate execution and trusted gate definitions outside the worker's writable checkout. Bootstrap also mounts candidate `.git` and supervisor context read-only so worker code cannot install host-executed Git hooks or alter reviewer evidence. Workers can propose changes to gate files; those changes need review and cannot disable the supervisor's existing checks in that same attempt. Test results include target selection so “six specs passed” cannot masquerade as “all firmware tests passed”.

For probabilistic behavior use supplied RNG decisions; use real source citations in expectations. Reserve a held-out fixture set to reduce an agent satisfying only the examples it wrote itself.

## Resource limits and isolation

Initial limits to configure, not an authorization to spend automatically:

- One implementing worker; up to two parallel read-only researchers/reviewers.
- One bounded task per implementation run, 30-minute attempt timeout, two repair attempts.
- Configured daily/whole-run model budget. Fail closed when cost telemetry is unknown unless an explicit token/request cap fallback is configured; do not treat zero quoted cost as free.
- Limit build parallelism and cache size; isolate CMake build directories per worktree/toolchain/configuration.
- Stop on repeated identical failures/no meaningful progress; blacklist a blocked task for that batch.
- Terminate child process trees on timeout, especially on Windows; validate cleanup and Git leases on restart.

Run Pi and its tools **inside a disposable Linux VM/container or dedicated development account** for unattended operation. The firmware is low stakes; the host's personal files and credentials are not part of the experiment. Do not mount the entire home, Docker socket, USB devices or the host Pi agent directory. Use only necessary provider credentials and no Git push credentials; remove origin push capability in the autonomous environment. Workspace cwd is not filesystem isolation.

Provision once: pinned Pi, compiler/libstdc++ with required C++23 features, Ninja/CMake, GCC multilib, ARM/QEMU and firmware toolchain. Dependency download/network bootstrap is a separate phase; cache/restrict build network after bootstrap. The current Windows GCC 13 is not the full-suite baseline.

## Efficiency

- Planner decomposes by coherent behavior slices, not individual files.
- Cache dependencies/toolchains; never rebuild firmware for a docs-only task.
- Use targeted host checks in repair loops; full integration checks at accepted milestones.
- Fresh bounded context per task, with durable short decision summaries; avoid perpetual mega-sessions.
- Retrieve only relevant manual sections and source slices. Use local extracted manual text with provenance, not repeated PDF downloads.
- Cheap deterministic checks before model review; one independent review after passing gates.
- Select models by measured task success/cost; architectural research may need higher reasoning than formatting fixes. No assumed cheap-model requirement.

## Supervisor acceptance tests (required before unattended launch)

Synthetic Pi streams/processes must cover: failed assistant with zero exit, missing settled event, retry after agent_end, malformed/partial JSONL, Unicode/newline framing, stdout/stderr pressure, cumulative usage double-counting, absent prices, timeout with child processes, reviewer invalid JSON, source/test tampering, stale base revision, interrupted integration and restart recovery.

Launch progression: offline fixture tests → dry-run queue/worktrees → one live low-risk task → bounded batch → unattended run. Neither trust nor plausible assistant reports substitute for these tests.
