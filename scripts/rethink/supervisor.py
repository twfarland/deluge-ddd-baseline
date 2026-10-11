#!/usr/bin/env python3
"""Serial, bounded Pi/Docker task supervisor. No third-party Python dependencies."""

import argparse
from contextlib import contextmanager, nullcontext
from contextvars import ContextVar
from dataclasses import asdict
from datetime import datetime, timezone
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import time
import uuid

from check_plan import validate_queue
from process import PiStream, RunError, run_process
from research import prepare_inputs

ROOT = Path(__file__).resolve().parents[2]
PROTECTED = ("AGENTS.md", ".gitattributes", ".pi/", "scripts/rethink/", "docs/rethink/tasks.json", "docs/rethink/publication-contract.md", "docs/rethink/scheduling-limits-contract.md", "docs/rethink/handoff-contract.md", "docs/rethink/allocation-validation-contract.md", "docs/rethink/reposition-contract.md", "docs/rethink/resumption-contract.md", "docs/rethink/codec-contract.md", "docs/rethink/sample-clock-contract.md", "docs/rethink/synthesis-contract.md")
PROFILES = {"T009": "commission", "T001": "baseline", "T002": "research", "T003": "core-model", "T004": "core-edit", "T005": "core-play", "T006": "core-conditions", "T007": "core-cross-screen", "T011": "batch-commission", "T012": "batch-commission", "T013": "core-publication", "T014": "core-bounded-play", "T015": "core-handoff", "T016": "core-faults", "T017": "core-reposition", "T018": "core-resumption", "T019": "core-codec", "T020": "core-sample-clock", "T021": "core-synthesis"}
SCOPED_TASKS = {
    "T019": ("codec-contract.md", "codec-policy.md", "codec_policy_sha256"),
    "T020": ("sample-clock-contract.md", "sample-clock-policy.md", "sample_clock_policy_sha256"),
    "T021": ("synthesis-contract.md", "synthesis-policy.md", "synthesis_policy_sha256"),
}
HOST_DEADLINE = ContextVar("host_deadline", default=None)
ACTIVE_LEASE = ContextVar("active_lease", default=None)


class CleanupError(RunError):
    pass


def cleanup_failed(resource, error):
    owner = ACTIVE_LEASE.get()
    if owner:
        owner["retain"] = True  # Retain ownership even if writing the diagnostic fails.
        try:
            value = json.loads(owner["path"].read_text(encoding="utf-8"))
            value.update(cleanup_required=True, cleanup_resource=resource, cleanup_error=str(error))
            atomic_json(owner["path"], value)
        except (OSError, ValueError):
            pass
    return CleanupError(f"cleanup unverified for {resource}: {error}; lease retained for explicit recovery")


class NoReadyTask(RunError):
    pass


def bounded_timeout(cap):
    deadline = HOST_DEADLINE.get()
    if deadline is None:
        return cap
    remaining = deadline - time.monotonic()
    if remaining <= 0:
        raise RunError("batch wall-time budget exhausted")
    return min(cap, remaining)


def atomic_json(path, value):
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_name(path.name + ".tmp")
    with temporary.open("w", encoding="utf-8") as stream:
        json.dump(value, stream, indent=2, ensure_ascii=False)
        stream.write("\n")
        stream.flush()
        os.fsync(stream.fileno())
    os.replace(temporary, path)


def git(root, *args):
    return subprocess.check_output(["git", "-C", str(root), *args], text=True, encoding="utf-8", timeout=bounded_timeout(120)).strip()


def clean(root):
    return not git(root, "status", "--porcelain", "--untracked-files=all")


def process_alive(pid):
    if os.name == "nt":
        import ctypes
        kernel = ctypes.windll.kernel32
        kernel.OpenProcess.restype = ctypes.c_void_p
        handle = kernel.OpenProcess(0x1000, False, pid)
        if not handle:
            return False
        try:
            code = ctypes.c_ulong()
            return bool(kernel.GetExitCodeProcess(ctypes.c_void_p(handle), ctypes.byref(code))) and code.value == 259
        finally:
            kernel.CloseHandle(ctypes.c_void_p(handle))
    try:
        os.kill(pid, 0)
        return True
    except ProcessLookupError:
        return False
    except PermissionError:
        return True


@contextmanager
def control_lock(path):
    """Stable OS lock serializes controllers AND recovery; never unlink this file."""
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("a+b") as stream:
        if stream.tell() == 0:
            stream.write(b"\0")
            stream.flush()
        stream.seek(0)
        try:
            if os.name == "nt":
                import msvcrt
                msvcrt.locking(stream.fileno(), msvcrt.LK_NBLCK, 1)
            else:
                import fcntl
                fcntl.flock(stream.fileno(), fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError as exc:
            raise RunError("supervisor control lock held; controller/recovery already owns this checkout") from exc
        try:
            yield
        finally:
            stream.seek(0)
            if os.name == "nt":
                msvcrt.locking(stream.fileno(), msvcrt.LK_UNLCK, 1)
            else:
                fcntl.flock(stream.fileno(), fcntl.LOCK_UN)


@contextmanager
def lease(path, run_id, kind="task"):
    path = Path(path)
    with control_lock(path.with_name("supervisor.guard")):
        with lease_record(path, run_id, kind):
            yield


@contextmanager
def lease_record(path, run_id, kind):
    path.parent.mkdir(parents=True, exist_ok=True)
    try:
        fd = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
    except FileExistsError:
        raise RunError(f"supervisor lease exists: {path}; inspect/recover explicitly")
    with os.fdopen(fd, "w", encoding="utf-8") as stream:
        json.dump({"pid": os.getpid(), "run_id": run_id, "kind": kind}, stream)
    owner = {"path": path, "retain": False}
    token = ACTIVE_LEASE.set(owner)
    try:
        yield
    finally:
        ACTIVE_LEASE.reset(token)
        if not owner["retain"]:
            path.unlink(missing_ok=True)


def validate_review(text, task_id):
    try:
        review = json.loads(text)
    except ValueError as exc:
        raise RunError("reviewer did not return a JSON object") from exc
    if not isinstance(review, dict) or review.get("task_id") != task_id:
        raise RunError("review task_id mismatch")
    if review.get("decision") not in {"accept", "revise", "blocked"}:
        raise RunError("invalid review decision")
    if not isinstance(review.get("summary"), str) or not review["summary"].strip():
        raise RunError("review summary missing")
    if not isinstance(review.get("unverified"), list) or not all(isinstance(x, str) for x in review["unverified"]):
        raise RunError("invalid review unverified list")
    if not isinstance(review.get("findings"), list):
        raise RunError("review findings missing")
    for finding in review["findings"]:
        if not isinstance(finding, dict) or finding.get("severity") not in {"high", "medium", "low"}:
            raise RunError("invalid review finding")
        if not all(isinstance(finding.get(x), str) and finding[x].strip() for x in ("path", "reason")):
            raise RunError("incomplete review finding")
    if review["decision"] == "accept" and any(x["severity"] in {"high", "medium"} for x in review["findings"]):
        raise RunError("review accepts unresolved significant findings")
    return review


def inspect_changes(workspace, base):
    # Attributes can execute configured Git filters during add; reject changes before staging.
    attributes = workspace / ".gitattributes"
    try:
        expected = git(workspace, "show", f"{base}:.gitattributes")
    except subprocess.CalledProcessError:
        expected = None
    if attributes.is_symlink() or (attributes.read_text(encoding="utf-8").strip() if attributes.exists() else None) != expected:
        raise RunError("worker changed protected Git attributes")
    # Docker mounts .git read-only, so worker code cannot install host-side hooks/config.
    git(workspace, "add", "--all")
    changed = git(workspace, "diff", "--cached", "--name-only", base).splitlines()
    for path in changed:
        if path.startswith(PROTECTED) or path.startswith(".agent-context/"):
            raise RunError(f"worker changed protected policy/evidence: {path}")
    deleted = git(workspace, "diff", "--cached", "--diff-filter=D", "--name-only", base).splitlines()
    if any(path.startswith("tests/") for path in deleted):
        raise RunError("worker removed existing tests")
    # Catch accidental skipped tests; not a proof against an adversarial worker.
    diff = git(workspace, "diff", "--cached", "--unified=0", base, "--", "tests")
    if re.search(r"^\+.*(?:DISABLED_|\.skip\(|GTEST_SKIP|IGNORE_TEST)", diff, re.MULTILINE):
        raise RunError("worker introduced skipped tests")
    if not changed:
        raise RunError("task produced no tracked changes")
    git(workspace, "diff", "--cached", "--check")
    return changed


def container_args(image, workspace, name, credentials=None, trusted=None, readonly=False):
    args = ["docker", "run", "--rm", "--name", name, "--init", "--cap-drop=ALL",
            "--security-opt=no-new-privileges", "--pids-limit=256", "--memory=4g", "--cpus=2",
            "--mount", f"type=bind,source={workspace.resolve()},target=/workspace" + (",readonly" if readonly else "")]
    if (workspace / ".git").is_dir():
        args += ["--mount", f"type=bind,source={(workspace / '.git').resolve()},target=/workspace/.git,readonly"]
    if (workspace / ".agent-context").is_dir():
        args += ["--mount", f"type=bind,source={(workspace / '.agent-context').resolve()},target=/workspace/.agent-context,readonly"]
    if credentials:
        args += ["--mount", f"type=bind,source={credentials.resolve()},target=/home/agent/.pi/agent"]
    if trusted:
        args += ["--mount", f"type=bind,source={trusted.resolve()},target=/trusted,readonly"]
    return args + [image]


def remove_container(name):
    try:
        subprocess.run(["docker", "rm", "-f", name], stdout=subprocess.DEVNULL,
                       stderr=subprocess.DEVNULL, timeout=30, check=False)
        result = subprocess.run(["docker", "container", "inspect", "--format", "{{.Id}}", name],
                                capture_output=True, text=True, encoding="utf-8", timeout=30, check=False)
        absent = re.search(r"No such (?:object|container): " + re.escape(name) + r"\s*$", result.stderr)
        if result.returncode == 0 or not absent:
            raise RunError(f"Docker did not establish absence (inspect exit {result.returncode}): {result.stderr.strip()}")
    except (Exception, KeyboardInterrupt) as exc:
        raise cleanup_failed(name, exc) from exc


def remove_credentials(path):
    try:
        if path.exists():
            shutil.rmtree(path)
        if path.exists():
            raise RunError("credential directory still exists")
    except (Exception, KeyboardInterrupt) as exc:
        raise cleanup_failed(str(path), exc) from exc


def run_container(argv, workspace, log, timeout, name, on_event=None):
    try:
        return run_process(argv, workspace, log, bounded_timeout(timeout), on_event)
    finally:
        remove_container(name)  # Kill container descendants even if docker client timed out.


def prepare_credentials(destination, provider):
    agent_dir = Path(os.environ.get("PI_CODING_AGENT_DIR", Path.home() / ".pi/agent"))
    auth = json.loads((agent_dir / "auth.json").read_text(encoding="utf-8"))
    if provider not in auth:
        raise RunError(f"no stored credentials for {provider}; configure Pi auth first")
    destination.mkdir(parents=True, exist_ok=True)
    atomic_json(destination / "auth.json", {provider: auth[provider]})
    try:
        (destination / "auth.json").chmod(0o600)
    except OSError:
        pass
    atomic_json(destination / "settings.json", {
        "cacheWarming": "off", "retry": {"maxRetries": 1}, "compaction": {"enabled": False},
        "defaultProjectTrust": "never", "enableAnalytics": False,
    })


def select_task(queue, state, requested=None, retry_blocked=False):
    integrated = {key for key, value in state.get("tasks", {}).items() if value.get("status") == "integrated"}
    integrated |= {x["id"] for x in queue["tasks"] if x["status"] == "integrated"}
    for task in queue["tasks"]:
        runtime = state.get("tasks", {}).get(task["id"], {})
        if requested and task["id"] != requested:
            continue
        if runtime.get("status") in {"integrated", "running", "validating", "reviewing", "accepted", "interrupted", "integrating"}:
            continue
        if runtime.get("status") == "blocked" and not (retry_blocked and requested == task["id"]):
            continue
        if task["status"] not in {"pending", "ready", "retry"}:
            continue
        if task["id"] not in PROFILES or not set(task["depends_on"]).issubset(integrated):
            continue
        return task
    raise NoReadyTask("no ready task with a trusted gate profile; inspect queue/state")


def load_queue(root):
    plan = root / "docs/rethink"
    queue = json.loads((plan / "tasks.json").read_text(encoding="utf-8"))
    scenarios = set(re.findall(r"\| (CORE-\d{3}) \|", (plan / "behavior.md").read_text(encoding="utf-8")))
    errors = validate_queue(queue, scenarios)
    if errors:
        raise RunError("; ".join(errors))
    return queue


def apply_seed_patch(source, workspace, base, head, patch_path):
    # Patch bytes are a wire format: strip()/Windows newline conversion can corrupt hunks.
    patch = subprocess.check_output(["git", "-C", str(source), "diff", "--binary", base, head], timeout=bounded_timeout(120))
    Path(patch_path).write_bytes(patch)
    git(workspace, "apply", str(patch_path))


def integrate(root, workspace, base, head):
    if not clean(root) or git(root, "rev-parse", "HEAD") != base:
        raise RunError("integration branch changed or is dirty; candidate retained, no overwrite/rebase")
    git(root, "fetch", "--no-tags", str(workspace), head)
    git(root, "merge", "--ff-only", head)
    if git(root, "rev-parse", "HEAD") != head:
        raise RunError("integration HEAD mismatch")


def execute(args):
    root = args.root.resolve()
    if not clean(root):
        raise RunError("commit/stash integration checkout changes before a live run")
    queue = load_queue(root)
    runs = root / ".agent-runs"
    state_path = runs / "state.json"
    state = json.loads(state_path.read_text(encoding="utf-8")) if state_path.exists() else {"tasks": {}}
    task = select_task(queue, state, args.task, getattr(args, "retry_blocked", False))
    run_id = datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ") + "-" + uuid.uuid4().hex[:8]
    run_dir = runs / run_id
    base = git(root, "rev-parse", "HEAD")
    if args.command == "dry-run":
        print(json.dumps({"task": task, "base": base, "profile": PROFILES[task["id"]],
                          "workspace": str(run_dir / "workspace"), "model_calls": 0}, indent=2))
        return 0
    if task["id"] in {"T011", "T012"} and not getattr(args, "_batch_id", None):
        raise RunError("commissioning successors run only inside a bounded batch")
    image = subprocess.check_output(["docker", "image", "inspect", args.image, "--format", "{{.Id}}"], text=True, timeout=bounded_timeout(30)).strip()
    record = {"task_id": task["id"], "run_id": run_id, "base": base, "image": image,
              "provider": args.provider, "model": args.model, "status": "running", "stages": [],
              "limits": {"tokens": args.max_tokens, "requests": args.max_requests,
                         "reported_cost": args.max_cost, "timeout": args.timeout},
              "profile": PROFILES[task["id"]], "supervisor_pid": os.getpid()}
    workspace = run_dir / "workspace"
    trusted = run_dir / "trusted"
    credentials = getattr(args, "_batch_credentials", run_dir / "credentials")
    tokens, requests, cost = 0, 0, 0.0

    def save(status):
        record["status"] = status
        atomic_json(run_dir / "result.json", record)
        state["tasks"][task["id"]] = {"status": status, "run_id": run_id, "head": record.get("head"), "base": base}
        atomic_json(state_path, state)
        print(f"[{run_id}] {task['id']}: {status}", flush=True)

    batch_id = getattr(args, "_batch_id", None)
    if batch_id:
        owner = json.loads((runs / "supervisor.lock").read_text(encoding="utf-8"))
        if owner.get("pid") != os.getpid() or owner.get("run_id") != batch_id or owner.get("kind") != "batch":
            raise RunError("batch does not own supervisor lease")
        record["batch_id"] = batch_id
    guard = nullcontext() if batch_id else lease(runs / "supervisor.lock", run_id)
    with guard:
        callback = getattr(args, "_on_run_created", None)
        if callback:
            callback(run_id)
        save("running")
        try:
            # Independent clone avoids mounting a worktree's shared host .git directory.
            git(root, "clone", "--no-local", "--no-hardlinks", "--quiet", str(root), str(workspace))
            git(workspace, "checkout", "--quiet", "-b", f"agent/{run_id}", base)
            git(workspace, "remote", "remove", "origin")
            git(workspace, "config", "user.name", "Deluge agent supervisor")
            git(workspace, "config", "user.email", "agent@localhost")
            with (workspace / ".git/info/exclude").open("a", encoding="utf-8") as stream:
                stream.write("\n.agent-context/\n")
            shutil.copytree(Path(__file__).parent, trusted, ignore=shutil.ignore_patterns("__pycache__"))
            record["gate_hash"] = hashlib.sha256((trusted / "gates.py").read_bytes()).hexdigest()
            record["task_hash"] = hashlib.sha256(json.dumps(task, sort_keys=True).encode()).hexdigest()
            name = f"deluge-{run_id}-preflight"
            preflight = run_container(container_args(image, workspace, name, trusted=trusted, readonly=True) +
                                      ["python3", "/trusted/gates.py", "preflight", "--root", "/workspace"],
                                      workspace, run_dir / "preflight", args.gate_timeout, name)
            record["stages"].append({"role": "preflight", "returncode": preflight.returncode, "error": preflight.error})
            if preflight.error == "KeyboardInterrupt":
                raise KeyboardInterrupt
            if preflight.error or preflight.returncode:
                raise RunError("supervisor/image preflight failed before model invocation; inspect preflight logs")
            seed_run = getattr(args, "seed_run", None)
            if seed_run:
                if not re.fullmatch(r"[0-9]{8}T[0-9]{6}Z-[0-9a-f]{8}", seed_run):
                    raise RunError("invalid seed run ID")
                seed_dir = runs / seed_run
                seed = json.loads((seed_dir / "result.json").read_text(encoding="utf-8"))
                if seed.get("task_id") != task["id"] or seed.get("status") != "blocked" or not seed.get("head"):
                    raise RunError("seed must be a blocked same-task candidate with a recorded head")
                if git(seed_dir / "workspace", "rev-parse", "HEAD") != seed["head"] or not clean(seed_dir / "workspace"):
                    raise RunError("seed workspace does not match recorded candidate")
                patch_path = run_dir / "seed.patch"
                apply_seed_patch(seed_dir / "workspace", workspace, seed["base"], seed["head"], patch_path)
                record["seed_run"] = seed_run
            if not batch_id or not credentials.exists():
                prepare_credentials(credentials, args.provider)
            context = workspace / ".agent-context"
            context.mkdir()
            atomic_json(context / "task.json", task)
            if task["id"] == "T013":
                policy = root / "docs/rethink/publication-contract.md"
                shutil.copyfile(policy, context / "publication-policy.md")
                record["publication_policy_sha256"] = hashlib.sha256(policy.read_bytes()).hexdigest()
            if task["id"] == "T014":
                policy = root / "docs/rethink/scheduling-limits-contract.md"
                shutil.copyfile(policy, context / "scheduling-limits-policy.md")
                record["scheduling_limits_policy_sha256"] = hashlib.sha256(policy.read_bytes()).hexdigest()
            if task["id"] == "T015":
                policy = root / "docs/rethink/handoff-contract.md"
                shutil.copyfile(policy, context / "handoff-policy.md")
                record["handoff_policy_sha256"] = hashlib.sha256(policy.read_bytes()).hexdigest()
            if task["id"] == "T016":
                policy = root / "docs/rethink/allocation-validation-contract.md"
                shutil.copyfile(policy, context / "allocation-policy.md")
                record["allocation_policy_sha256"] = hashlib.sha256(policy.read_bytes()).hexdigest()
            if task["id"] == "T017":
                policy = root / "docs/rethink/reposition-contract.md"
                shutil.copyfile(policy, context / "reposition-policy.md")
                record["reposition_policy_sha256"] = hashlib.sha256(policy.read_bytes()).hexdigest()
            if task["id"] == "T018":
                policy = root / "docs/rethink/resumption-contract.md"
                shutil.copyfile(policy, context / "resumption-policy.md")
                record["resumption_policy_sha256"] = hashlib.sha256(policy.read_bytes()).hexdigest()
            if task["id"] in SCOPED_TASKS:
                contract, context_name, digest_key = SCOPED_TASKS[task["id"]]
                policy = root / "docs/rethink" / contract
                shutil.copyfile(policy, context / context_name)
                record[digest_key] = hashlib.sha256(policy.read_bytes()).hexdigest()
            if batch_id:
                atomic_json(context / "batch.json", {**args._batch_context, "base": base})
            if task["id"] == "T002":
                record["research_input_hash"] = prepare_inputs(root, context, getattr(args, "research_dir", None))
            repair = ""
            for attempt in range(args.repairs + 1):
                record["attempt"] = attempt
                save("running")
                prompt = (f"Implement only task {task['id']}. Read .agent-context/task.json and AGENTS.md, "
                          "docs/rethink/scope.md, architecture.md and behavior.md. The supervisor owns gates/review/integration. "
                          "Do not modify AGENTS.md, .gitattributes, .pi/, scripts/rethink/, docs/rethink/tasks.json or .agent-context/. "
                          "Do not commit, publish, flash, install global services or ask routine questions. "
                          "Record limitations honestly; do not claim tests passed unless executed. "
                          "Avoid broad git status/diff/check scans in the Windows-bind workspace: these can block "
                          "in host filesystem IO beyond tool timeouts. Supervisor owns Git/diff checks. Inspect only "
                          "specific task files, run focused tests, finish the ledger and return promptly. " + repair)
                if task["id"] == "T001":
                    prompt += (" The required ledger path is docs/rethink/baseline-t001.md. "
                               "Read scripts/rethink/gates.py for the exact trusted baseline profile. "
                               "The container now includes linux-libc-dev:i386; preflight checks BOTH 32/64-bit <cerrno>/<print>. "
                               "Do not patch test source/CMake to compensate for missing container headers. "
                               "If a prior ledger/pins exist, reuse them and update only evidence that needs rerunning. "
                               "Avoid broad git status/diff scans on Windows bind mounts; the supervisor owns Git checks. "
                               "Finish implementation promptly and reserve budget for the independent reviewer. "
                               "Do not claim ARM/firmware success where toolchains are unavailable.")
                if task["id"] in {"T011", "T012"}:
                    prompt += (" This is live batch commissioning, documentation-only. Read .agent-context/batch.json, "
                               "scripts/rethink/batch.py, supervisor.py and test_batch.py. Write only "
                               f"docs/rethink/batch-{task['id'].lower()}.json and matching .md. "
                               "JSON must copy task_id, batch_id, ordinal, base, previous_runs from the context, with "
                               "checks (nonempty command/status/evidence list) and limitations (nonempty string list). "
                               "Execute only planning/offline batch tests needed to inventory the environment; mark "
                               "supervisor integration/budget/lease/recovery claims as supervisor-owned, not worker passes. "
                               "Explain remaining reported-usage/in-flight, container/network and launch durability limits. "
                               "For T012 inspect the prior commissioning ledger now in this clone and reconcile it with "
                               "previous_runs and the new base; do not invent runtime visibility. Do not run live nested "
                               "supervisors or modify harness/policy/core. Finish promptly for independent review.")
                if task["id"] in SCOPED_TASKS:
                    contract, context_name, _ = SCOPED_TASKS[task["id"]]
                    prompt += (f" Read COMPLETE readonly .agent-context/{context_name}; it is normative for this "
                               "task, including exact API semantics/limits/precedence/evidence and new target/report/ledger "
                               "names. Implement ONLY that small boundary, no global/services/UI/device discovery. "
                               "Preserve EVERY old source/test/demo/observer; add NEW focused tests, actual end-to-end "
                               "self-checking demo and isolated positive-M ordinal allocation test source. All prior "
                               "normal/native-sanitized targets/reports stay mandatory; include this task's new ones. "
                               "Use independent numeric/wire goldens, full owned state and input preservation/retry "
                               "comparisons; do not imply historical/audible/hardware/RT parity. Only src/core/, "
                               "tests/core/, docs/rethink/ outputs; no protected changes. Record actual commands/results/"
                               "failures/limits in the specified ledger. Select Ninja and sequential -j2 builds; "
                               "avoid concurrent builds of all configurations or broad Git scans. Finish for review.")
                if task["id"] == "T021":
                    prompt += (" Source review blocked a retained candidate for quadratic event identity scans and "
                               "repeated vector erasure during simultaneous retirement. P023 O(frames*voices+events) "
                               "must be met, not weakened in ledger. Use bounded-width identity indexing and stable "
                               "constant-time unlink/retirement staging (e.g. fixed-width radix-index current/event "
                               "IDs once, event-to-slot lookup and temporary indexed linked active order). Preserve "
                               "original voice mix/inspection order and partition identity/state. Do not substitute "
                               "unordered_map expected-only complexity or O(log n)/linear lookup while claiming strict "
                               "linear work. Keep helpers private/small, no generic allocation framework; transient "
                               "storage remains allocating/finite-input-size and must be disclosed. Add dense same-frame "
                               "and simultaneous multi-voice retirement tests, preserving ALL old tests. Run focused "
                               "native then fresh other ABI/sanitized sequentially. The old candidate is NOT accepted. "
                               "Record old gate numbers-header failure and source review finding/repair honestly.")
                if task["id"] == "T018":
                    prompt += (" Read COMPLETE readonly .agent-context/resumption-policy.md P020. Add bounded "
                               "functional Always late-note resumption, preserving P019 head-only API. Enumerate "
                               "eligible overlapping past heads directly with finite occurrence/event/sounding limits; "
                               "no unbounded generation/postfilter or conditional history invention. Append optional "
                               "checked musical occurrence identity default null for all ordinary events, exact resumed "
                               "Off pairing/order. New tests/demo/fault source only; all old test/demo/observer sources "
                               "unchanged. Add CoreResumePlay with actual atomic refusal/retry of old-Off/resumed-On "
                               "batch and prepared future scheduling. Existing eight-target ordinary/native sanitizer "
                               "trusted gates require 20 operation reports including resume. Only src/core/, tests/core/, "
                               "docs/rethink/ outputs; no protected contract/harness/queue changes. Record actual "
                               "commands/counts/failures/limits in core-t018.md. No conditional chase or device/RT parity. "
                               "Finish promptly for separate review; use legal checked fixture values.")
                if task["id"] == "T017":
                    prompt += (" Read complete readonly .agent-context/reposition-policy.md P019 and relevant "
                               "P015/P016/P017/P018 invariants. Implement functional head-only reposition with a "
                               "distinct checked unwrapped musical destination and one default-zero runtime musical "
                               "anchor, independent of physical origin/cursor. Update actual scheduler/iteration, "
                               "checked horizons and publication alignment; preserve all zero-anchor behavior. "
                               "No chasing or historical full seek claim: source distinctions are in P019. Add new "
                               "focused tests (old 119 tests/four demos/two allocation tests unchanged), actual "
                               "CoreRepositionPlay atomic refusal/retry/ownership demo, and new isolated fault test "
                               "source with real reposition ordinal report. Existing 18 fault cases/observer unchanged. "
                               "All seven targets pass both ABIs and native sanitizers under trusted core-reposition. "
                               "Only src/core/, tests/core/, docs/rethink/ outputs; no protected policies/scripts/queue "
                               "edits. Record commands/results/failures/limits in core-t017.md. Finish promptly and "
                               "reserve independent review budget. No UI/rows/device/RT/full chase promise.")
                if task["id"] == "T016":
                    prompt += (" Read complete readonly .agent-context/allocation-policy.md P018 and "
                               "scripts/rethink/allocation_gate.py for the exact required 18 operation labels/report "
                               "schema and independent native sanitizer gate. Add isolated pinned-CppUTest "
                               "CoreAllocationTests with real test-only new failure interception and scoped exhaustive "
                               "observed-ordinal sweeps, complete preserved-input/balance comparisons and successful "
                               "M+1 sentinel/control equivalence. Do not alter all 119 existing tests/four demo sources, "
                               "protected contracts/scripts/queue or production allocators. If core defect reproduced, "
                               "make the smallest justified repair and report it. Read pinned framework config: "
                               "CPPUTEST_MEM_LEAK_DETECTION_DISABLED ON disables its global new replacements. "
                               "Run ordinary 64/32-bit and native ASan/UBSan/LSan builds (all six targets); no "
                               "suppressions or detect_leaks=0. Trusted compiler controls are already commissioned. "
                               "Keep injector bookkeeping allocation-free and ASan-compatible (no intrusive headers). "
                               "Only src/core/, tests/core/, docs/rethink/ are writable task outputs. Record exact "
                               "counts/results/failures/limits in docs/rethink/core-t016.md; supervisor acceptance "
                               "is pending. Finish promptly for independent review; no device/RT/all-path proof.")
                if task["id"] == "T015":
                    prompt += (" Implement functional bounded preparation and checked playback adoption under the "
                               "complete readonly .agent-context/handoff-policy.md P017. Read current performance, "
                               "bounded tests and P015/P016 selectively; reuse the actual bounded engine on an owned "
                               "copy, no duplicate scheduler/framework. Prepared plan owns immutable complete before "
                               "snapshot/runtime, replacement and actual batch/consumption; copy-only/rvalue copies "
                               "must avoid invalid moved-from plans. Adoption validates complete current values and "
                               "returns an owned proposal WITHOUT mutating current or exposing unchecked replacement. "
                               "Only modify src/core/, tests/core/, docs/rethink/; preserve all 105 prior tests and "
                               "THREE demos unchanged; no protected contracts/queue/scripts edits. Add focused "
                               "lifetime/cap/error/staleness/ABA/equivalence tests and real CoreHandoffPlay executable "
                               "with probabilistic tickets, atomic nonthrowing shell refusal/retry and ownership swap. "
                               "Fresh 64/32-bit gates require CoreTests plus all FOUR demos. Record exact commands, "
                               "invariants/results/limits in docs/rethink/core-t015.md. No generic failing-sink "
                               "transaction, concurrent/one-shot ownership, allocation-free RT or hardware claims. "
                               "Use pinned CppUTest, no third framework; implement promptly and reserve review budget.")
                if task["id"] == "T014":
                    prompt += (" Implement bounded forward scheduling/backpressure under the complete readonly "
                               ".agent-context/scheduling-limits-policy.md P016 contract. Read existing performance "
                               "implementation/tests and P015 selectively. Add explicit per-call event, retained "
                               "sounding and due-tick limits, zero valid, with typed atomic failures. Enforce during "
                               "processing, not after a fully unbounded batch; failed conditional groups count work. "
                               "Preserve existing unbounded host conveniences and every prior test/demo unchanged. "
                               "Only modify src/core/, tests/core/, docs/rethink/; do not change protected contracts, "
                               "queue, scripts or policy. Add focused limit/equivalence/retry/publication tests and "
                               "real CoreBoundedPlay executable/CTest. Trusted fresh 64/32-bit gates require CoreTests "
                               "and all THREE demos. Use pinned CppUTest, no new framework. Record exact commands, "
                               "precedence/invariants/results/limits in docs/rethink/core-t014.md; update coverage "
                               "honestly. No bounded stop/publication, sink transaction, allocation-free RT or hardware "
                               "claims. Build promptly and reserve independent review budget.")
                if task["id"] == "T013":
                    prompt += (" Implement only cursor-boundary active snapshot publication/reconciliation. Read the "
                               "readonly .agent-context/publication-policy.md in full; it is the protected normative P015 "
                               "contract, not a demand for exact historical parity. Read existing performance/editing APIs, "
                               "tests and core-t005/t006/t007 ledgers selectively. Prefer a functional operation returning "
                               "an owned replacement player and release batch; keep immutable Clip nonassignable and "
                               "avoid shared ownership, a command framework or global discovery. No ticket draws or "
                               "history/activation/phase reset during publication. Follow the explicit finite-deadline, "
                               "sustain-suppression, cursor-due-release, checked future-onset/horizon and rejection policies. "
                               "Only modify src/core/, tests/core/, docs/rethink/; do not change the protected publication "
                               "contract, queue, scripts or other policy. Preserve every prior core test and keep "
                               "CoreEditPlay unchanged. Add publication tests and a real self-checking CoreLiveEditPlay "
                               "executable/CTest entry; both demos and CoreTests are mandatory in fresh 64/32-bit gates. "
                               "Use existing pinned CppUTest, no third framework. Record exact commands, policy/invariants "
                               "and limits in docs/rethink/core-t013.md; update behavior/architecture only for actual "
                               "coverage. Build promptly in ignored dirs or /tmp and reserve independent review budget. "
                               "Seek, resize, mute/rows, audio/device wiring, persistence and bounded RT remain deferred.")
                if task["id"] == "T007":
                    prompt += (" Implement captured cross-screen editing scope and atomic repeated edit planning under P006. "
                               "Read P006/P012 in sequencing-research.md/contract JSON and relevant composition/editing APIs "
                               "and tests; do not restart research. Only change src/core/, tests/core/, docs/rethink/. "
                               "Preserve all existing value/edit/performance/condition tests and CoreEditPlay. "
                               "Scope is clip-keyed editor metadata, NOT authored Clip or runtime player state. Represent "
                               "Disabled versus Enabled(positive captured tick interval) explicitly. Capture visible span "
                               "supplied at activation, enable only if it is smaller than clip length; later zoom/scroll "
                               "inputs must not silently rewrite it. Deactivation discards capture, reactivation recaptures. "
                               "Wrong-clip input must reject; resize normalization disables when interval>=new loop length. "
                               "Project persistence/wiring is future work; supply an owned metadata value, no global registry. "
                               "For a valid target t in the loop and captured I, plan t%I+k*I in [0,loopLength) in ascending "
                               "order. Disabled means selected position only. No off-loop trailing copy. This pitched slice "
                               "has no independent row loops; document that limitation, do not fake row discovery. "
                               "Implement repeated creation/deletion and property length/velocity/condition edits through "
                               "a narrow checked API. No automation or transport repetition. Missing corresponding notes "
                               "are unchanged for property/deletion edits; creation validates every intended location. "
                               "Shell supplies explicit creation identities; no hidden ID generation/callback/RNG. "
                               "Planner must not bind stale targets and silently overwrite later changes: checked snapshot "
                               "preconditions must reject wrong/stale clip input before applying the whole plan. "
                               "Reuse T004 staging/change sets so one repeated gesture yields one semantic undo/redo. "
                               "Invalid identity/collision/overflow/generated member rejects the whole plan, not partial "
                               "hidden edits. Retain finite/sustain distinction and original condition alternatives. "
                               "Explicitly reject unsupported repeated sustain/articulation combinations instead of "
                               "inventing multiple nonzero-onset drones; never infer sustain from length equality. "
                               "Keep audition/display/zoom discovery/publication/history stacks/devices out of editing. "
                               "Test capture versus later zoom, two clip scopes/isolation, disable/reactivate/resize, "
                               "hidden/offscreen positions/nonmultiple lengths, nonzero target modulo, explicit IDs, "
                               "missing correspondents, velocity/condition/length retention, atomic rejection after a "
                               "valid generated member, one undo restoring every member and stale redo/replan. "
                               "Read core_gate.py; run both ABIs and CoreEditPlay. Record exact results/invariants/limits "
                               "in core-t007.md and update scenario coverage honestly; finish promptly/reserve review budget.")
                if task["id"] == "T006":
                    prompt += (" Implement original authored condition evaluation and integrate it with the forward player. "
                               "Read P007/P008/P009/P014 in sequencing-research.md and sequencing-contracts.json, "
                               "src/core/performance.*, relevant tests and core-t005.md. These are accepted explicit fork "
                               "policies, not assumptions of exact historical release equivalence. Do not restart research. "
                               "Only change src/core/, tests/core/, docs/rethink/. Preserve model/edit and Always playback "
                               "coverage and CoreEditPlay's existing self-checking trace. Update the formerly unsupported "
                               "condition tests intentionally as this capability is now implemented; do not drop them silently. "
                               "Build a small functional simultaneous-onset evaluator with explicit iteration/history and "
                               "caller-supplied random tickets [0,20), never global RNG or distribution tests. Schedule groups "
                               "per playing clip instance/absolute tick, stable pitched-lane/note identity ordering. "
                               "Fresh 5..95 percent members alone form exclusivity; sum each member including duplicates. "
                               "When sum=100 draw one weighted ticket selecting exactly one member; otherwise one draw per "
                               "distinct fresh percentage ascending, shared among its members. Always/iteration/latched "
                               "nonmembers do not veto exclusivity. No RNG for Always/iteration or known history reads. "
                               "Latch uses history snapshot strictly before batch tick, not same-tick fresh results; unknown "
                               "history uses one fallback draw per p after fresh draws, in ascending p order. "
                               "History commit must follow P008 direct/complement priority, including p50, colliding p30/p70, "
                               "exclusive any-winner-per-percentage and fresh-over-fallback priority. History persists across "
                               "ordinary loops; stop/restart/new activation clear it. Runtime state is not composition. "
                               "Iteration N-of-M uses zero-based clip repeat index, pass iff index%M=N-1; no independent "
                               "row-loop support exists yet, label that limitation. Conditional sustain retries on later "
                               "loop onsets when rejected and stops condition evaluation/draws once sounding. "
                               "Expose checked ticket input/consumption so callers can replay the same script across split "
                               "windows without hidden draws. Insufficient/invalid tickets and other errors must not partially "
                               "commit runtime, history or output. Preserve deterministic same-tick release/onset ordering. "
                               "Keep old Always-only schedule convenience if useful; no-ticket conditional calls must fail "
                               "explicitly when randomness is required, not invent a ticket. No new test framework or UI. "
                               "Tests: every exclusive ticket for duplicate/mixed weights; shared outcomes; mixed Always/iteration "
                               "and latched groups; cold/known/complement latch, same-tick snapshot and direct collisions; "
                               "all 35 N/M alternatives; history looping/reset/isolation; conditional drone retry/no-retrigger; "
                               "partitioned versus unsplit trace/final-state/ticket-consumption; atomic shortage/invalid-input. "
                               "Read core_gate.py; execute both ABIs plus CoreEditPlay and record commands/results/invariants/ "
                               "remaining publication/seek/row/device/RT limits in core-t006.md and honest scenario coverage. "
                               "Do not implement multiplication, cross-screen, devices or active-edit publication yet. "
                               "Finish promptly and reserve independent-review budget; use ignored build directories.")
                if task["id"] == "T005":
                    prompt += (" Implement a REAL forward virtual-time performance slice over the accepted authored/edit values. "
                               "Read relevant src/core/, tests/core/, core-t003/004 ledgers and P004/P007/P008/P009 policies "
                               "selectively; do not restart research. Read core_gate.py for the trusted two-ABI gate. "
                               "Only change src/core/, tests/core/, docs/rethink/. Preserve all 33 existing runtime tests "
                               "and compile-time guards. Add explicit runtime clip-instance state, activation origin/cursor, "
                               "sounding-event identities and timed on/off traces; no global time, RNG, devices or UI. "
                               "Use checked wide absolute time and documented overflow/error behavior. Author data stays immutable. "
                               "Schedule half-open contiguous windows [begin,end); adjacent partitions must exactly equal "
                               "an unsplit trace including deterministic same-tick order and final runtime state. "
                               "Reject stale/backward/skipped windows without partial mutation; empty windows must be explicit. "
                               "Handle initial onsets, finite gates crossing loop/window boundaries, overlapping/multi-loop gates "
                               "with distinct runtime event ownership, and sustained loops that start once and never retrigger "
                               "while active. At equal ticks release before replacement onset. Define stop/deactivate/restart "
                               "release exactly once; stopped/repeated-stop behavior and activation identity must be explicit. "
                               "State and results should be owned/immutable or caller-owned with rigorous lifetime/capacity "
                               "contracts. Avoid per-tick traversal; scheduling cost should follow due events, not raw tick count. "
                               "Playback may initially support Always only; reject other authored conditions explicitly before "
                               "state/output changes rather than silently ignore them. Probability evaluation is T006. "
                               "No real-time allocation/timing claims: document host allocation/event-volume limitations. "
                               "Snapshot publication during running playback may be explicitly deferred; do not falsely claim "
                               "active-edit reconciliation or full release parity. Stop/play ownership must still be tested. "
                               "Add tests/core host executable target AND CTest entry named CoreEditPlay, demonstrating "
                               "enter/edit, undo/redo, two forward loops of finite+sustained events to a recording sink, then stop; "
                               "it must assert a meaningful expected trace and return nonzero on mismatch. Shell print/output "
                               "belongs in tests/core/, not the core. CoreTests and existing CppUTest remain. "
                               "Test partition invariance across multiple boundaries, finite overlap/event pairing, drones, "
                               "same-tick order, empty/invalid windows, stop/restart, time overflow and unsupported conditions. "
                               "Execute both 64/32-bit builds and record commands/results/coverage/limits in core-t005.md, "
                               "updating behavior coverage honestly. Do not implement device/audio/clock/probability/UI. "
                               "Finish promptly and reserve independent-review budget; use ignored build directories.")
                if task["id"] == "T004":
                    prompt += (" Implement atomic semantic note edits and reversible changes over the accepted immutable "
                               "composition model. Read src/core/, tests/core/, core-t003.md and the relevant P012/P004 "
                               "handoff policies selectively; do not restart behavioral research. Read core_gate.py. "
                               "Only change src/core/, tests/core/, docs/rethink/. Preserve existing value tests and invariants. "
                               "Use small intent-level commands for creation/head toggle/deletion and length changes, with "
                               "explicit head/tail targets rather than treating tails as extra onsets. Define checked preconditions "
                               "and a reversible change-set API; undo and redo must reject stale/wrong-clip inputs atomically. "
                               "Whole validated before/after values are an acceptable simple first change set; avoid event sourcing, "
                               "universal command buses or mutation via borrowed spans. IDs and input mapping are supplied by shell. "
                               "Rejected multi-edit transactions must leave the supplied clip and undo state unchanged. "
                               "Keep conditional sustain representable; do not infer sustain from duration equality. "
                               "Editing must not invoke audition, display, transport, devices, globals, clocks or RNG. "
                               "Use recording-effect fixtures in tests for stopped-versus-running audition delegation, clearly "
                               "labeling any fixture-only interaction mapping; do not pretend physical UI is implemented. "
                               "Cover enter/remove, head versus tail, length changes, undo/redo cycles, stale/wrong identity, "
                               "collision/overflow failures, whole-transaction rejection, immutability, and retained T003 tests. "
                               "Do not implement playback, cross-screen repetition or full UI yet. Reuse CoreTests/CppUTest. "
                               "Execute tests for both ABIs, document exact commands/results/coverage/limits in core-t004.md "
                               "and update behavior coverage. Trusted gates rebuild 64/32-bit and independently review invariants. "
                               "Use ignored build-rethink-core-* or /tmp directories; finish promptly and reserve review budget.")
                if task["id"] == "T003":
                    prompt += (" Build the first REAL portable composition slice, not more research/scaffolding. "
                               "Read docs/rethink/sequencing-research.md and sequencing-contracts.json selectively. "
                               "Read scripts/rethink/core_gate.py for exact trusted requirements. "
                               "Create src/core/CMakeLists.txt with a small independent target and tests/core/CMakeLists.txt "
                               "as a standalone CMake project. Reuse the existing pinned CppUTest revision directly in "
                               "tests/core/CMakeLists.txt; register the test executable as CoreTests. "
                               "Use modern C++ and small checked value types; explicit constructors/factories must prevent "
                               "invalid positions, durations, velocities and identities, including narrowing/overflow. "
                               "Create immutable authored note and clip values with aggregate validation and no mutable backdoors. "
                               "Represent finite gates versus sustained-loop articulation explicitly; equal finite duration and "
                               "loop length must NOT silently mean sustain. Keep runtime history/iterations/voices/editor scope out. "
                               "Avoid constraining synth pitch to MIDI without evidence; adapter pitch limits are separate. "
                               "Choose/document reversible collision and looping invariants, including cross-boundary finite gates, "
                               "duplicate IDs/onsets, sustain onset and nonzero loops. Do not implement scheduler, edits or devices. "
                               "Condition types may reflect original alternatives but do not implement probability evaluation yet. "
                               "Core includes only approved standard headers or its own files. No legacy target/include/global, "
                               "filesystem, display, clock or RNG discovery; no third test framework. "
                               "Only change src/core/, tests/core/ and docs/rethink/. Do not wire into legacy firmware yet. "
                               "Execute tests and record exact commands/results/invariants/limitations in docs/rethink/core-t003.md; "
                               "update behavior coverage honestly (value-model tests do not prove drone playback). "
                               "Trusted gates build from tests/core with gcc/g++14 in BOTH -m64 and -m32 and inspect compile sources. "
                               "Use /tmp or ignored build-rethink-core-* for worker builds. Reserve independent-review budget; "
                               "implement promptly and avoid broad Git scans on Windows mounts.")
                if task["id"] == "T002":
                    prompt += (" Read .agent-context/research/manifest.json and selectively inspect its page-separated manuals "
                               "and historical source files. These inputs are read-only, local, and not to be committed. "
                               "Research all eight task scenarios, especially probability membership/precedence, shared outcome, "
                               "latching history/reset, N-of-M encoding, drone release, captured cross-screen interval, "
                               "classic head/tail/audition gestures and view-versus-playback mode. Compare community additions. "
                               "Write docs/rethink/sequencing-research.md and sequencing-contracts.json; update behavior.md and sources.md. "
                               "Read scripts/rethink/research.py for the required JSON schema. Cite manual version/printed+PDF pages "
                               "and historical file/functions/lines. Do not equate the first open-source commit to exact official 4.x. "
                               "Separate observed legacy bugs from chosen normative fork policy. Choose reversible, simple explicit "
                               "policies for unspecified reset/release/precedence rules; do not leave core-blocking ambiguity. "
                               "Keep changes documentation-only; do not implement the core or rewrite the harness. "
                               "Do not copy full manual text into tracked documents. No firmware/hardware or musical-test claims. "
                               "If contracts/report already exist, verify them selectively and preserve the completed investigation; "
                               "do not restart or re-read every source. Refresh manifest identity/provenance as needed. "
                               "The pack now includes historical functions.cpp so the independent reviewer can inspect the codec. "
                               "Finish promptly, reserve budget for independent review, and do not expand task scope.")
                if task["id"] == "T009":
                    prompt += (" Write docs/rethink/baseline_environment.json and a concise baseline-commission.md. "
                               "Inventory this container and run a C++23 <print> probe plus planning checks. "
                               "No need to build the whole firmware or install extra tools for this commissioning task. "
                               "JSON ledger fields: platform, compiler, cmake, ninja, pi, checks (list of command/status/evidence objects), "
                               "limitations. Each check status must be exactly passed, failed, not-run or blocked. "
                               "Mark full host/32-bit/QEMU/firmware/hardware baseline unverified/not-run. "
                               "If deliverables already exist, verify/update them rather than repeat all research. "
                               "A previously recorded /trusted import failure was a supervisor defect now fixed; "
                               "describe it as historical, not the current candidate's gate result.")
                name = f"deluge-{run_id}-{attempt}-implement"
                stream = PiStream(args.max_tokens - tokens, args.max_requests - requests,
                                  None if args.max_cost is None else args.max_cost - cost)
                argv = container_args(image, workspace, name, credentials) + [
                    "pi", "--offline", "--no-approve", "--no-extensions", "--no-skills", "--no-themes",
                    "--no-prompt-templates", "--tools", "read,bash,edit,write", "--mode", "json",
                    "--provider", args.provider, "--model", args.model, "--thinking", args.thinking,
                    "--session-dir", "/tmp/pi-sessions", "--", prompt]
                stage = {"role": "implement", "attempt": attempt, "returned": False}
                record["stages"].append(stage)
                try:
                    result = run_container(argv, workspace, run_dir / f"attempt-{attempt}/implement", args.timeout, name, stream.feed)
                    stage.update(returned=True, process={**asdict(result), "stdout": str(result.stdout), "stderr": str(result.stderr)})
                finally:
                    tokens += stream.tokens + stream.partial_tokens
                    requests += stream.requests
                    cost += stream.cost + stream.partial_cost
                    stage.update(stream.summary())
                if result.error == "KeyboardInterrupt":
                    raise KeyboardInterrupt
                if result.error:
                    raise RunError(result.error)
                text = stream.finish(result.returncode)
                (run_dir / f"attempt-{attempt}/implementation.txt").write_text(text, encoding="utf-8")
                changed = inspect_changes(workspace, base)
                # Flatten worker commits into one supervisor-owned candidate; preserve original base parent.
                git(workspace, "reset", "--soft", base)
                git(workspace, "commit", "--quiet", "-m", f"Agent {task['id']}: {task['title']}")
                head = git(workspace, "rev-parse", "HEAD")
                record.update(head=head, changed=changed)
                save("validating")
                name = f"deluge-{run_id}-{attempt}-gates"
                argv = container_args(image, workspace, name, trusted=trusted) + [
                    "python3", "/trusted/gates.py", PROFILES[task["id"]], "--root", "/workspace"]
                gate = run_container(argv, workspace, run_dir / f"attempt-{attempt}/gates", args.gate_timeout, name)
                record["stages"].append({"role": "gates", "attempt": attempt, "head": head,
                                         "returncode": gate.returncode, "error": gate.error, "seconds": gate.seconds})
                if gate.error == "KeyboardInterrupt":
                    raise KeyboardInterrupt
                if gate.error or gate.returncode:
                    repair = "\nRepair failed trusted gates. Diagnostics: " + gate.stdout.read_text(encoding="utf-8", errors="replace")[-16000:] + gate.stderr.read_text(encoding="utf-8", errors="replace")[-8000:]
                    if attempt < args.repairs:
                        continue
                    raise RunError("trusted gates failed; candidate retained")
                if not clean(workspace) or git(workspace, "rev-parse", "HEAD") != head:
                    raise RunError("gate changed tracked candidate state")
                (context / "diff.patch").write_text(git(workspace, "diff", base, head), encoding="utf-8")
                atomic_json(context / "evidence.json", record)
                (context / "gates.log").write_text(gate.stdout.read_text(encoding="utf-8", errors="replace")[-24000:] + gate.stderr.read_text(encoding="utf-8", errors="replace")[-12000:], encoding="utf-8")
                save("reviewing")
                prompt = (f"Independently review task {task['id']}. Read .agent-context/task.json, diff.patch, evidence.json, gates.log, "
                          "AGENTS.md and relevant sources. Use only read-only tools; no edits. "
                          "The supervisor ran trusted gates on the stated revision. Inspect actual source/test changes. "
                          "Do not require firmware/hardware results for the commissioning or source-research tasks. "
                          "For T002 inspect the read-only research pack and independently challenge citations, probability "
                          "precedence/history, drones, cross-screen scope, classic gestures and community/original distinctions. "
                          "Structural research gates do NOT certify musical semantics. Judge whether explicit chosen fork "
                          "policies unblock T003–T007 without false historical equivalence or unsupported coverage claims. "
                          "For T003 inspect checked construction, conversions/overflow, aggregate consistency and immutable "
                          "access/lifetime; challenge finite-versus-sustain semantics, loop-crossing/collision policies, "
                          "pitch scope, dependency graph and negative tests. Model tests do not establish playback/RT/hardware. "
                          "Do not require legacy firmware integration, editing or playback for this initial value-model task. "
                          "For T004 challenge atomicity, stale undo/redo and identity preconditions, head/tail edits, "
                          "ownership/lifetimes and failures without partial mutation; verify existing value tests remain. "
                          "Audition/display must stay outside editing. Fixture-only interaction is not physical UI coverage. "
                          "Do not require playback or firmware wiring for this task. "
                          "For T005 challenge window partition invariance and final state, same-tick order, long/overlapping "
                          "finite event ownership, sustained lifetime, exact stop/restart releases, cursor/identity/time overflow "
                          "guards and atomic rejection. Inspect CoreEditPlay's actual expected trace, retained tests and "
                          "unsupported-condition behavior. Do not require probability evaluation, active-edit publication "
                          "or device integration where explicitly deferred; do not accept false RT/coverage claims. "
                          "For T006 compare actual evaluator/player against P007/P008/P009: group membership/draw order, "
                          "duplicate-weight exclusivity, sharing, strict prior-tick history snapshot, complement/direct "
                          "priorities, resets/isolation, all iteration alternatives, conditional sustain retry/no-retrigger, "
                          "ticket consumption/shortage atomicity and stochastic partition invariance. Confirm prior Always "
                          "traces/model/edit tests remain and unsupported tests were migrated honestly. Physical devices, "
                          "independent row loops, publication/seek and multiplication may remain explicitly deferred. "
                          "For T007 compare actual scope/planning against P006: captured interval versus zoom, clip "
                          "binding/resize normalization, modulo/loop bounds, explicit IDs, missing correspondents, all "
                          "property edits, stale plan/precondition handling, whole-plan failure and one undo/redo group. "
                          "Challenge sustain/articulation ambiguity and retention of prior tests. Persistence, physical "
                          "UI, independent row loops and publication may remain explicitly deferred. "
                          "For T020/T021 read complete readonly sample-clock-policy.md/synthesis-policy.md for "
                          "the actual task. Challenge rational representable-result arithmetic, origin/error/"
                          "quantization order, strong parameter types and complete event identities; sine/ADSR "
                          "discrete goldens/phase/retirement, duplicate/missing/mismatch and atomic private progress, "
                          "incremental voice/frame/event bounds, owned results/partition/retry equivalence. Verify "
                          "actual native-to-performance-to-sample-to-render demo, no discovery, old sources "
                          "unchanged, all ten/eleven normal/native-sanitized targets and 23/24 actual fault reports. "
                          "No audio/RT/device/official parity inference. "
                          "For T019 read complete .agent-context/codec-policy.md P021: inspect actual endian/"
                          "signed/wire arithmetic, canonical variants and bounded preallocation, factory validation, "
                          "error precedence, all truncations/mutation/golden independent bytes and owning lifetimes. "
                          "No runtime/editor/patch persistence or filesystem in codec. Challenge 32-bit count overflow, "
                          "input immutability, native playback demo, 22 actual fault reports and nine normal/sanitized "
                          "targets. Reject official import/durability/CRC/exhaustive/RT claims or old-source weakening. "
                          "For T018 read complete .agent-context/resumption-policy.md P020: challenge eligible "
                          "past-head arithmetic and huge-position/overlap bounded enumeration, zero/exact caps/"
                          "precedence, conditional rejection, unique optional occurrence identities/default old "
                          "traces, old-Off-before-resumed-On order, physical/logical remaining deadline checks, "
                          "complete unchanged inputs/history/reset, publication/adoption/scheduling/stop pairing, "
                          "actual atomic refusal/retry demo and complete metadata trace/state. All old sources "
                          "unchanged; eight normal/sanitized binaries and 20 actual fault reports. Reject historical "
                          "conditional/sample/full seek parity or RT/device claims. "
                          "For T017 read complete .agent-context/reposition-policy.md P019; challenge dual-clock "
                          "types/default anchors, release/new activation/reset semantics and head-only/source limits. "
                          "Check mapped iteration, checked end/head/finite-release horizons, error precedence and "
                          "complete unchanged inputs; preserve P015 initial alignment and phase/history/promises. "
                          "Check P017 guards include new anchor even same physical phase/empty plans, restart zero, "
                          "bounded/partition/random equivalence, actual refused release offer and no-throw adoption "
                          "in CoreRepositionPlay, complete trace/state, 19 actual fault reports and all seven normal/"
                          "sanitized binaries. Reject old-test weakening, negative/fabricated origin, hidden counter "
                          "wrap/chasing/full historical parity, suppression or RT/device claims. "
                          "For T016 read complete .agent-context/allocation-policy.md P018 and trusted "
                          "allocation_gate.py. Challenge actual new interception/matching deletion, every measured "
                          "ordinal (positive M and real bad_alloc), no assertions/setup/inspection while armed, "
                          "RAII reset, complete before-state/plan/ticket preservation, live block balance, meaningful "
                          "retry/M+1 control equivalence, required 18 operation matrix and real printed assertions. "
                          "Verify test-only isolated linking, ASan-compatible allocation boundaries, actual sanitized "
                          "source flags/runtime/control diagnostics and all six actual binaries. Reject suppressions, "
                          "skips/old-test weakening or exhaustive/RT/device claims; quantify selected-fixture limits. "
                          "For T015 read .agent-context/handoff-policy.md; challenge immutable owned preparation "
                          "through the actual bounded engine, full before-snapshot/runtime adoption guards, "
                          "history/ownership/phase/ticket preservation, copy/rvalue coherence, typed error propagation "
                          "and input immutability, same-cursor publication staleness/semantic ABA, partition/direct "
                          "equivalence, empty/no-op versus nonempty replay, and actual probabilistic refusal/retry "
                          "in CoreHandoffPlay. Confirm all throwing work precedes that particular atomic nonthrowing "
                          "sink offer and ownership/offset adoption. Do not accept arbitrary sink rollback, concurrent "
                          "ownership, globally one-shot plans or device/RT guarantees. "
                          "For T014 read .agent-context/scheduling-limits-policy.md and challenge incremental cap "
                          "enforcement (not unbounded post-filtering), failed-condition due-tick accounting, zero/exact "
                          "bounds, preexisting oversized sounding, same-tick Off/On slot reuse, staged error atomicity "
                          "including draws, unchanged legacy conveniences/demos, bounded/unbounded and prefix-retry "
                          "equivalence with publication/history, and actual shell backpressure in CoreBoundedPlay. "
                          "Do not accept allocation-free RT, globally bounded CPU, bounded other commands or external "
                          "sink transaction claims without evidence. "
                          "For T013 read .agent-context/publication-policy.md and challenge its actual implementation: "
                          "functional input/output ownership and allocation-failure atomicity, complete expected snapshot "
                          "guards, exact cursor and unsupported resize, preserved origin/activation/history/iteration, "
                          "old finite deadlines/velocities/identities, retained sustain suppression, due-at-cursor release "
                          "ordering/no duplicates, conditional inserted sustain retry, checked aligned pending onsets and "
                          "horizon, stop/restart on the new snapshot, and identical trace/state across schedule partitions "
                          "with the same publication sequence. Verify retained CoreEditPlay and real CoreLiveEditPlay, "
                          "not canned outputs. No muted/seek/device/RT/full historical-parity claim is justified. "
                          "For T011/T012 independently inspect batch.py, changed supervisor lifecycle/budget/recovery, "
                          "test_batch.py and commissioning context/ledgers. Challenge shared caps, blocked/dependency "
                          "scheduling, exclusive lease, exact-parent integration, missing-usage failure and crash recovery. "
                          "The harness itself is trusted and worker-protected; report defects there for operator repair, "
                          "not worker policy weakening. Do not infer hard billing/security/daemon durability guarantees. "
                          "Return exactly one JSON object with task_id, decision (accept/revise/blocked), "
                          "findings (list of severity high/medium/low, path, reason), unverified (string list), summary. "
                          "Do not accept significant unresolved defects or claim evidence you did not inspect.")
                name = f"deluge-{run_id}-{attempt}-review"
                stream = PiStream(args.max_tokens - tokens, args.max_requests - requests,
                                  None if args.max_cost is None else args.max_cost - cost)
                argv = container_args(image, workspace, name, credentials, readonly=True) + [
                    "pi", "--offline", "--no-approve", "--no-extensions", "--no-skills", "--no-themes",
                    "--no-prompt-templates", "--tools", "read,grep,find,ls", "--mode", "json",
                    "--provider", args.provider, "--model", args.model, "--thinking", args.thinking,
                    "--session-dir", "/tmp/pi-sessions", "--", prompt]
                stage = {"role": "review", "attempt": attempt, "returned": False}
                record["stages"].append(stage)
                try:
                    result = run_container(argv, workspace, run_dir / f"attempt-{attempt}/review", args.timeout, name, stream.feed)
                    stage.update(returned=True, error=result.error)
                finally:
                    tokens += stream.tokens + stream.partial_tokens
                    requests += stream.requests
                    cost += stream.cost + stream.partial_cost
                    stage.update(stream.summary())
                if result.error == "KeyboardInterrupt":
                    raise KeyboardInterrupt
                if result.error:
                    raise RunError(result.error)
                review = validate_review(stream.finish(result.returncode), task["id"])
                atomic_json(run_dir / f"attempt-{attempt}/review.json", review)
                if review["decision"] != "accept":
                    repair = "\nRepair independent review findings: " + json.dumps(review)
                    if review["decision"] == "revise" and attempt < args.repairs:
                        continue
                    raise RunError(f"review decision: {review['decision']}")
                if not clean(workspace) or git(workspace, "rev-parse", "HEAD") != head:
                    raise RunError("review changed candidate state")
                save("accepted")
                if args.integrate:
                    save("integrating")
                    integrate(root, workspace, base, head)
                    # Fast-forward keeps the exact already validated tree/commit; no rebase/merge result.
                    save("integrated")
                break
        except (Exception, KeyboardInterrupt) as exc:
            record["error"] = str(exc) or type(exc).__name__
            record["interrupted"] = isinstance(exc, KeyboardInterrupt)
            record["cleanup_complete"] = not isinstance(exc, CleanupError)
            save("blocked")
            print(record["error"], file=sys.stderr)
            return 1
        finally:
            try:
                if not batch_id:
                    remove_credentials(credentials)
            except CleanupError as exc:
                record.update(cleanup_complete=False, cleanup_error=str(exc))
                raise
            finally:
                record["total_usage"] = {"tokens": tokens, "requests": requests, "reported_cost": cost}
                atomic_json(run_dir / "result.json", record)
    return 0


def recover(root):
    with control_lock(root / ".agent-runs/supervisor.guard"):
        return recover_owned(root)


def recover_owned(root):
    runs = root / ".agent-runs"
    lock = runs / "supervisor.lock"
    if lock.exists():
        value = json.loads(lock.read_text(encoding="utf-8"))
        if process_alive(value["pid"]):
            raise RunError("supervisor PID is still alive; refusing recovery")
        if value.get("kind") == "batch":
            from batch import recover_batch
            return recover_batch(root, value)
        run = runs / value["run_id"]
        record = json.loads((run / "result.json").read_text(encoding="utf-8"))
        for attempt in range(record.get("attempt", 0) + 1):
            for role in ("implement", "review", "gates"):
                remove_container(f"deluge-{value['run_id']}-{attempt}-{role}")
        remove_container(f"deluge-{value['run_id']}-preflight")
        remove_credentials(run / "credentials")
        state_path = runs / "state.json"
        state = json.loads(state_path.read_text(encoding="utf-8"))
        # An interrupted integration may already have fast-forwarded. No automatic acceptance or rerun.
        record["status"] = "interrupted"
        record["recovery_head"] = git(root, "rev-parse", "HEAD")
        atomic_json(run / "result.json", record)
        state["tasks"][record["task_id"]]["status"] = "interrupted"
        atomic_json(state_path, state)
        lock.unlink()
        print(f"Recovered interrupted run {value['run_id']}; candidate/evidence retained, no integration performed.")
    else:
        print("No abandoned lease to recover.")
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("command", choices=["dry-run", "run", "batch", "recover", "status"])
    parser.add_argument("--root", type=Path, default=ROOT)
    parser.add_argument("--task")
    parser.add_argument("--max-tasks", type=int, default=4, help="Maximum attempted tasks in one batch")
    parser.add_argument("--max-seconds", type=int, default=7200, help="Whole-batch wall-time budget (cleanup may overrun)")
    parser.add_argument("--retry-blocked", action="store_true", help="Explicitly retry the requested blocked task")
    parser.add_argument("--seed-run", help="Reuse a recorded blocked candidate's patch on current integration HEAD")
    parser.add_argument("--image", default="deluge-agent:bootstrap")
    parser.add_argument("--research-dir", type=Path, help="T002 local official PDFs and page-separated text; copied into read-only context")
    parser.add_argument("--provider")
    parser.add_argument("--model")
    parser.add_argument("--thinking", default="medium")
    parser.add_argument("--timeout", type=int, default=900)
    parser.add_argument("--gate-timeout", type=int, default=900)
    parser.add_argument("--max-tokens", type=int, default=200000)
    parser.add_argument("--max-requests", type=int, default=40)
    parser.add_argument("--max-cost", type=float)
    parser.add_argument("--repairs", type=int, choices=[0, 1, 2], default=1)
    parser.add_argument("--integrate", action="store_true", help="Fast-forward an independently accepted exact candidate")
    args = parser.parse_args()
    if min(args.timeout, args.gate_timeout, args.max_tokens, args.max_requests, args.max_tasks, args.max_seconds) <= 0:
        parser.error("limits must be positive")
    if args.max_cost is not None and (not __import__("math").isfinite(args.max_cost) or args.max_cost <= 0):
        parser.error("max-cost must be finite and positive")
    if (args.retry_blocked or args.seed_run) and not args.task:
        parser.error("retry/seed requires an explicit --task")
    if args.seed_run and not args.retry_blocked:
        parser.error("seed-run requires --retry-blocked")
    if args.command == "batch" and (args.task or args.retry_blocked or args.seed_run or not args.integrate):
        parser.error("batch requires --integrate and forbids task/retry/seed overrides")
    if args.command in {"run", "batch"} and not (args.provider and args.model):
        parser.error("live run requires explicit --provider and --model")
    try:
        if args.command == "recover":
            return recover(args.root.resolve())
        if args.command == "status":
            path = args.root / ".agent-runs/state.json"
            print(path.read_text(encoding="utf-8") if path.exists() else '{"tasks": {}}')
            return 0
        if args.command == "batch":
            from batch import run_batch
            return run_batch(args)
        return execute(args)
    except (RunError, OSError, ValueError, subprocess.SubprocessError) as exc:
        print(str(exc), file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
