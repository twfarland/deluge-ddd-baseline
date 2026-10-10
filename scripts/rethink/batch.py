"""Serial bounded task batches. Existing task executor owns gates/review/integration."""

from copy import copy
from datetime import datetime, timezone
import json
import math
import re
import time
import uuid

from process import RunError


def charge(used, usage):
    """Missing/invalid telemetry is not a free task. Cost remains reported-only."""
    if not isinstance(usage, dict):
        raise RunError("missing completed task usage; batch cannot continue safely")
    for key in ("tokens", "requests"):
        value = usage.get(key)
        if not isinstance(value, int) or isinstance(value, bool) or value < 0:
            raise RunError(f"invalid batch usage: {key}")
    cost = usage.get("reported_cost")
    if not isinstance(cost, (int, float)) or isinstance(cost, bool) or not math.isfinite(cost) or cost < 0:
        raise RunError("invalid batch reported cost")
    return {"tokens": used["tokens"] + usage["tokens"], "requests": used["requests"] + usage["requests"],
            "reported_cost": used["reported_cost"] + cost}


def remaining(args, used):
    return {"tokens": args.max_tokens - used["tokens"], "requests": args.max_requests - used["requests"],
            "reported_cost": None if args.max_cost is None else args.max_cost - used["reported_cost"]}


def exhausted(budget):
    return budget["tokens"] <= 0 or budget["requests"] <= 0 or (budget["reported_cost"] is not None and budget["reported_cost"] <= 0)


def run_batch(args):
    import supervisor as s
    if not args.integrate or args.task or getattr(args, "retry_blocked", False) or getattr(args, "seed_run", None):
        raise RunError("batch requires integration and no task/retry/seed override")
    root = args.root.resolve()
    runs = root / ".agent-runs"
    batch_id = datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ") + "-" + uuid.uuid4().hex[:8]
    directory = runs / batch_id
    record = {"kind": "batch", "run_id": batch_id, "supervisor_pid": s.os.getpid(), "status": "running",
              "started": datetime.now(timezone.utc).isoformat(), "runs": [], "active_run_id": None,
              "total_usage": {"tokens": 0, "requests": 0, "reported_cost": 0.0}, "cost_known": True, "usage_complete": True,
              "limits": {"tasks": args.max_tasks, "seconds": args.max_seconds, "tokens": args.max_tokens,
                         "requests": args.max_requests, "reported_cost": args.max_cost}}
    started = time.monotonic()
    deadline = started + args.max_seconds
    token = s.HOST_DEADLINE.set(deadline)

    def save():
        record["seconds"] = time.monotonic() - started
        s.atomic_json(directory / "result.json", record)

    def created(run_id):
        if not isinstance(run_id, str) or not re.fullmatch(r"[A-Za-z0-9_-]+", run_id):
            raise RunError("invalid child run identity")
        record["active_run_id"] = run_id
        save()  # Durable identity before the task can start a container or expose auth.

    try:
        with s.lease(runs / "supervisor.lock", batch_id, kind="batch"):
            if not s.clean(root):
                raise RunError("batch requires a clean integration checkout")
            expected = s.git(root, "rev-parse", "HEAD")
            record["base"] = expected
            save()
            state_path = runs / "state.json"
            state = json.loads(state_path.read_text()) if state_path.exists() else {"tasks": {}}
            state["latest_batch"] = batch_id
            s.atomic_json(state_path, state)
            attempted = set()
            try:
                while len(record["runs"]) < args.max_tasks:
                    budget = remaining(args, record["total_usage"])
                    if exhausted(budget):
                        record["status"] = "budget-exhausted"
                        break
                    if time.monotonic() >= deadline:
                        record["status"] = "time-exhausted"
                        break
                    if not s.clean(root) or s.git(root, "rev-parse", "HEAD") != expected:
                        raise RunError("integration changed between tasks; batch stopped without overwrite")
                    queue = s.load_queue(root)
                    state = json.loads(state_path.read_text()) if state_path.exists() else {"tasks": {}}
                    try:
                        task = s.select_task(queue, state)
                    except s.NoReadyTask:
                        record["status"] = "drained"
                        break
                    if task["id"] in attempted:
                        raise RunError("task selected twice in one batch; refusing to spin")
                    attempted.add(task["id"])
                    child = copy(args)
                    child.command, child.task = "run", task["id"]
                    child.max_tokens, child.max_requests, child.max_cost = budget["tokens"], budget["requests"], budget["reported_cost"]
                    child._batch_id, child._on_run_created = batch_id, created
                    child._batch_credentials = directory / "credentials"
                    child._batch_context = {"task_id": task["id"], "batch_id": batch_id,
                                            "ordinal": len(record["runs"]) + 1, "previous_runs": list(record["runs"]),
                                            "remaining_at_dispatch": budget}
                    code = s.execute(child)
                    active = record["active_run_id"]
                    if not active:
                        raise RunError("task executor returned without a recorded run")
                    result = json.loads((runs / active / "result.json").read_text(encoding="utf-8"))
                    if result.get("task_id") != task["id"] or result.get("batch_id") != batch_id or result.get("base") != expected:
                        raise RunError("task result identity/base mismatch")
                    try:
                        record["total_usage"] = charge(record["total_usage"], result.get("total_usage"))
                    except RunError:
                        record["usage_complete"] = False
                        raise
                    record["cost_known"] &= all(stage.get("cost_known", True) for stage in result.get("stages", []))
                    record["usage_complete"] &= all(stage.get("returned", False) and stage.get("settled", False) and stage.get("requests", 0) > 0 for stage in result.get("stages", [])
                                                     if stage.get("role") in {"implement", "review"})
                    item = {"task_id": task["id"], "run_id": active, "status": result["status"],
                            "base": expected, "head": result.get("head"), "usage": result["total_usage"]}
                    record["runs"].append(item)
                    # Bounded metadata reconciliation/cleanup may outlast the work deadline.
                    # Never launch a new stage here; without this, expiry prevents recording
                    # whether the last child safely integrated or remained blocked.
                    audit = s.HOST_DEADLINE.set(None)
                    try:
                        if result["status"] == "integrated" and code == 0:
                            head = result.get("head")
                            if not s.clean(root) or s.git(root, "rev-parse", "HEAD") != head or s.git(root, "rev-parse", f"{head}^") != expected:
                                raise RunError("integrated task is not the exact validated fast-forward child")
                            expected = head
                        elif result["status"] == "blocked" and code != 0:
                            if not s.clean(root) or s.git(root, "rev-parse", "HEAD") != expected:
                                raise RunError("blocked task changed integration; operator reconciliation required")
                        else:
                            raise RunError("task was not integrated or safely blocked; no automatic promotion")
                    finally:
                        s.HOST_DEADLINE.reset(audit)
                    record["head"] = expected
                    if not result.get("cleanup_complete", True):
                        record["status"] = "cleanup-required"
                        record["usage_complete"] = False
                        break  # Keep active identity/lease for verified recovery.
                    record["active_run_id"] = None
                    save()
                    print(f"BATCH {batch_id}: {task['id']} {result['status']}; usage={record['total_usage']}", flush=True)
                    if result.get("interrupted"):
                        record["usage_complete"] = False  # Interruption can hide an in-flight response.
                        record["status"] = "interrupted"
                        break
                    if not record["usage_complete"]:
                        record["status"] = "usage-incomplete"
                        break
                else:
                    record["status"] = "task-limit"
            except (Exception, KeyboardInterrupt) as exc:
                record["status"] = "interrupted" if isinstance(exc, KeyboardInterrupt) else "blocked"
                record["error"] = str(exc) or type(exc).__name__
            finally:
                try:
                    s.remove_credentials(directory / "credentials")
                except s.CleanupError as exc:
                    record.update(status="cleanup-required", cleanup_error=str(exc))
                save()
            return 1 if record["status"] in {"blocked", "interrupted", "usage-incomplete", "cleanup-required"} or any(item["status"] == "blocked" for item in record["runs"]) else 0
    finally:
        s.HOST_DEADLINE.reset(token)


def recover_batch(root, value):
    """Never resume/promote or infer charges after a controller crash."""
    import supervisor as s
    runs = root / ".agent-runs"
    if not isinstance(value.get("run_id"), str) or not re.fullmatch(r"[A-Za-z0-9_-]+", value["run_id"]):
        raise RunError("invalid recovery batch identity")
    path = runs / value["run_id"] / "result.json"
    record = json.loads(path.read_text(encoding="utf-8"))
    active = record.get("active_run_id")
    if active:
        if not isinstance(active, str) or not re.fullmatch(r"[A-Za-z0-9_-]+", active):
            raise RunError("invalid recovery child identity")
        child_path = runs / active / "result.json"
        if child_path.exists():
            child = json.loads(child_path.read_text(encoding="utf-8"))
            if child.get("batch_id") != value["run_id"]:
                raise RunError("recovery child batch identity mismatch")
            for attempt in range(child.get("attempt", 0) + 1):
                for role in ("implement", "review", "gates"):
                    s.remove_container(f"deluge-{active}-{attempt}-{role}")
            s.remove_container(f"deluge-{active}-preflight")
            s.remove_credentials(runs / active / "credentials")
            # A finalized child is already evidenced; never reclassify it by guessing HEAD.
            if child.get("status") not in {"integrated", "blocked", "accepted"} or "total_usage" not in child:
                child["status"] = "interrupted"
                child["recovery_head"] = s.git(root, "rev-parse", "HEAD")
                s.atomic_json(child_path, child)
                state_path = runs / "state.json"
                state = json.loads(state_path.read_text())
                state["tasks"][child["task_id"]]["status"] = "interrupted"
                s.atomic_json(state_path, state)
            record["recovery_child_status"] = child["status"]
            record["recovery_child_usage"] = child.get("total_usage")
            record["budget_incomplete"] = not any(item["run_id"] == active for item in record["runs"])
    s.remove_credentials(runs / value["run_id"] / "credentials")
    record["status"] = "interrupted"
    record["recovery_head"] = s.git(root, "rev-parse", "HEAD")
    record["recovery_note"] = "No automatic resume, promotion or missing-usage inference. Explicit new budget/reconciliation required."
    s.atomic_json(path, record)
    (runs / "supervisor.lock").unlink()
    print(f"Recovered interrupted batch {value['run_id']}; no resume/promotion performed.")
    return 0
