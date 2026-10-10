"""Batch held-out budgets, recovery and real-Git scheduling; no model/Docker calls."""

import json
from pathlib import Path
import subprocess
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch

from batch import charge, run_batch
from process import RunError, run_process
import supervisor as s


def task(identity, dependencies=()):
    return {"id": identity, "title": "Synthetic batch fixture", "status": "pending", "depends_on": list(dependencies),
            "deliverables": ["fixture"], "acceptance": ["fixture evidence"], "scenarios": []}


class BudgetTests(unittest.TestCase):
    def test_unknown_or_invalid_usage_not_free(self):
        used = {"tokens": 0, "requests": 0, "reported_cost": 0.0}
        for usage in (None, {}, {"tokens": True, "requests": 1, "reported_cost": 0},
                      {"tokens": 1, "requests": -1, "reported_cost": 0},
                      {"tokens": 1, "requests": 1, "reported_cost": float("nan")}):
            with self.subTest(usage=usage), self.assertRaises(RunError):
                charge(used, usage)
        self.assertEqual(charge(used, {"tokens": 20, "requests": 2, "reported_cost": 0}),
                         {"tokens": 20, "requests": 2, "reported_cost": 0.0})

    def test_expired_deadline_blocks_host_and_container_work(self):
        token = s.HOST_DEADLINE.set(0)
        try:
            with patch("supervisor.subprocess.check_output") as host:
                with self.assertRaisesRegex(RunError, "wall-time"):
                    s.git(Path.cwd(), "status")
                host.assert_not_called()
            with patch("supervisor.run_process") as process, patch("supervisor.remove_container"):
                with self.assertRaises(RunError):
                    s.run_container([], Path.cwd(), Path.cwd(), 10, "fixture")
                process.assert_not_called()
        finally:
            s.HOST_DEADLINE.reset(token)


class BatchTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name) / "repo"
        self.root.mkdir()
        s.git(self.root, "init", "--quiet")
        s.git(self.root, "config", "user.name", "Batch fixture")
        s.git(self.root, "config", "user.email", "batch@localhost")
        (self.root / ".gitignore").write_text("/.agent-runs/\n")
        (self.root / ".gitattributes").write_text("* text=auto\n*.md text eol=lf\n")
        self.plan = self.root / "docs/rethink"
        self.plan.mkdir(parents=True)
        (self.plan / "behavior.md").write_text("fixture")
        self.queue([task("T009"), task("T003", ["T009"])])
        self.args = SimpleNamespace(root=self.root, command="batch", task=None, integrate=True,
                                    retry_blocked=False, seed_run=None, max_tasks=4, max_seconds=60,
                                    max_tokens=100, max_requests=8, max_cost=1.0, image="fixture",
                                    provider="fixture", model="fixture", thinking="off", timeout=10,
                                    gate_timeout=10, repairs=0)
        self.calls = []

    def queue(self, tasks):
        s.atomic_json(self.plan / "tasks.json", {"schema_version": 1, "scope_profile": "official-core-4x",
                                                "baseline_revision": "12345678", "tasks": tasks})
        s.git(self.root, "add", "--all")
        s.git(self.root, "commit", "--quiet", "-m", "fixture queue")

    def record(self):
        state = json.loads((self.root / ".agent-runs/state.json").read_text())
        return json.loads((self.root / ".agent-runs" / state["latest_batch"] / "result.json").read_text())

    def fake(self, status="integrated", usage=None, incomplete=False, interrupted=False):
        def run(args):
            self.calls.append((args.task, args.max_tokens, args.max_requests, args.max_cost))
            identity = f"fixture-{len(self.calls)}"
            args._on_run_created(identity)
            base = s.git(self.root, "rev-parse", "HEAD")
            head = None
            if status == "integrated":
                (self.root / f"{args.task}.md").write_text("fixture integration")
                s.git(self.root, "add", "--all")
                s.git(self.root, "commit", "--quiet", "-m", args.task)
                head = s.git(self.root, "rev-parse", "HEAD")
            data = {"task_id": args.task, "batch_id": args._batch_id, "base": base, "head": head,
                    "status": status, "stages": [{"role": "implement", "settled": not incomplete, "returned": True, "requests": 2, "cost_known": False}],
                    "interrupted": interrupted}
            if usage != "missing":
                data["total_usage"] = usage or {"tokens": 30, "requests": 2, "reported_cost": 0.2}
            s.atomic_json(self.root / ".agent-runs" / identity / "result.json", data)
            state_path = self.root / ".agent-runs/state.json"
            state = json.loads(state_path.read_text())
            state["tasks"][args.task] = {"status": status, "run_id": identity, "head": head, "base": base}
            s.atomic_json(state_path, state)
            return 0 if status == "integrated" else 1
        return run

    def test_serial_dependency_and_shared_budget(self):
        with patch("supervisor.execute", side_effect=self.fake()):
            self.assertEqual(run_batch(self.args), 0)
        self.assertEqual(self.calls, [("T009", 100, 8, 1.0), ("T003", 70, 6, 0.8)])
        record = self.record()
        self.assertEqual(record["status"], "drained")
        self.assertEqual(record["total_usage"], {"tokens": 60, "requests": 4, "reported_cost": 0.4})
        self.assertFalse(record["cost_known"])
        self.assertEqual(record["runs"][1]["base"], record["runs"][0]["head"])
        self.assertIsNone(record["active_run_id"])
        self.assertFalse((self.root / ".agent-runs/supervisor.lock").exists())

    def test_blocked_task_does_not_spin_or_stall_unrelated(self):
        self.queue([task("T009"), task("T003", ["T009"]), task("T001")])
        good, bad = self.fake(), self.fake("blocked")
        def run(args):
            return bad(args) if args.task == "T009" else good(args)
        with patch("supervisor.execute", side_effect=run):
            self.assertEqual(run_batch(self.args), 1)
        self.assertEqual([item[0] for item in self.calls], ["T009", "T001"])
        self.assertEqual(self.record()["status"], "drained")

    def test_caps_stop_before_second_task(self):
        for field, value in (("max_tokens", 30), ("max_requests", 2), ("max_cost", 0.2), ("max_tasks", 1)):
            # Each subcase needs a fresh queue/runtime ledger; restore integrated fixture HEAD.
            with self.subTest(field=field):
                args = SimpleNamespace(**vars(self.args))
                setattr(args, field, value)
                state = {"tasks": {}}
                s.atomic_json(self.root / ".agent-runs/state.json", state)
                self.calls.clear()
                with patch("supervisor.execute", side_effect=self.fake("blocked")):
                    self.assertEqual(run_batch(args), 1)
                self.assertEqual(len(self.calls), 1)
                self.assertEqual(self.record()["status"], "task-limit" if field == "max_tasks" else "budget-exhausted")

    def test_unsettled_or_missing_usage_stops_not_free(self):
        for options in ({"incomplete": True}, {"usage": "missing"}):
            s.atomic_json(self.root / ".agent-runs/state.json", {"tasks": {}})
            self.calls.clear()
            with patch("supervisor.execute", side_effect=self.fake("blocked", **options)):
                self.assertEqual(run_batch(self.args), 1)
            self.assertEqual(len(self.calls), 1)
            self.assertIn(self.record()["status"], {"blocked", "usage-incomplete"})

    def test_accepted_candidate_is_not_automatically_promoted(self):
        with patch("supervisor.execute", side_effect=self.fake("accepted")):
            self.assertEqual(run_batch(self.args), 1)
        self.assertEqual(len(self.calls), 1)
        self.assertIn("no automatic promotion", self.record()["error"])

    def test_exclusive_lease_and_interrupt_stop(self):
        with s.lease(self.root / ".agent-runs/supervisor.lock", "other"), patch("supervisor.execute") as run:
            with self.assertRaises(RunError):
                run_batch(self.args)
            run.assert_not_called()
        with patch("supervisor.execute", side_effect=self.fake("blocked", interrupted=True)):
            self.assertEqual(run_batch(self.args), 1)
        self.assertEqual(self.record()["status"], "interrupted")
        self.assertEqual(len(self.calls), 1)

    def test_dirty_integration_between_tasks_stops(self):
        real = self.fake()
        def dirty(args):
            code = real(args)
            (self.root / "unexpected.txt").write_text("operator change")
            return code
        with patch("supervisor.execute", side_effect=dirty):
            self.assertEqual(run_batch(self.args), 1)
        self.assertEqual(len(self.calls), 1)
        self.assertIn("exact validated", self.record()["error"])

    def test_expired_work_time_still_accounts_last_child(self):
        now = [100.0]
        clock = SimpleNamespace(monotonic=lambda: now[0])
        self.args.max_seconds = 1
        real = self.fake()
        def slow(args):
            code = real(args)
            now[0] += 2
            return code
        with patch("batch.time", clock), patch("supervisor.time", clock), patch("supervisor.execute", side_effect=slow):
            self.assertEqual(run_batch(self.args), 0)
        self.assertEqual(self.record()["status"], "time-exhausted")
        self.assertEqual(len(self.calls), 1)
        self.assertEqual(self.record()["total_usage"]["tokens"], 30)

    def pipeline(self, cancel_gate=False, cleanup_error=False):
        output = subprocess.check_output
        seen = []
        def image_or_git(argv, **kwargs):
            return "sha256:fixture\n" if argv[:3] == ["docker", "image", "inspect"] else output(argv, **kwargs)
        def container(argv, workspace, log, timeout, name, on_event=None):
            identity = json.loads((workspace / ".agent-context/task.json").read_text())["id"] if (workspace / ".agent-context/task.json").exists() else None
            if name.endswith(("implement", "review")):
                self.assertEqual(argv[argv.index("--session-dir") + 1], "/tmp/pi-sessions")
            if name.endswith("implement"):
                (workspace / f"{identity}.md").write_text("fixture worker")
                context = json.loads((workspace / ".agent-context/batch.json").read_text())
                seen.append(context)
                text = "implemented fixture"
            elif name.endswith("review"):
                text = json.dumps({"task_id": identity, "decision": "accept", "findings": [], "unverified": ["synthetic"], "summary": "Fixture"})
            else:
                result = run_process([sys.executable, "-c", "print('fake gate')"], workspace, log, timeout)
                if cancel_gate and name.endswith("gates"):
                    result.error = "KeyboardInterrupt"
                return result
            events = [{"type": "message_start", "message": {"role": "assistant"}},
                      {"type": "message_end", "message": {"role": "assistant", "stopReason": "stop", "content": [{"type": "text", "text": text}],
                       "usage": {"totalTokens": 10, "cost": {"total": 0.1}}}}, {"type": "agent_settled"}]
            data = ("\n".join(json.dumps(e) for e in events) + "\n").encode()
            result = run_process([sys.executable, "-c", "import os;os.write(1," + repr(data) + ")"], workspace, log, timeout, on_event)
            if cleanup_error:
                with patch("supervisor.subprocess.run", side_effect=subprocess.TimeoutExpired("docker", 30)):
                    s.remove_container(name)  # Same verified-cleanup failure path as run_container's finally.
            return result
        with patch("supervisor.subprocess.check_output", side_effect=image_or_git), patch("supervisor.prepare_credentials", side_effect=lambda destination, provider: destination.mkdir(parents=True)) as credentials, patch("supervisor.run_container", side_effect=container):
            code = run_batch(self.args)
            self.assertEqual(credentials.call_count, 1)
        return code, seen, self.record()

    def test_real_git_fake_pi_full_two_task_pipeline(self):
        code, seen, record = self.pipeline()
        self.assertEqual(code, 0)
        self.assertEqual(record["total_usage"]["tokens"], 40)
        self.assertEqual(len(seen), 2)
        self.assertEqual(seen[1]["base"], record["runs"][0]["head"])
        self.assertEqual(seen[1]["previous_runs"], record["runs"][:1])
        self.assertTrue(s.clean(self.root))
        self.assertFalse((self.root / ".agent-runs" / record["run_id"] / "credentials").exists())

    def test_cleanup_failure_preserves_usage_and_lease_without_next_dispatch(self):
        self.queue([task("T009"), task("T001")])
        code, seen, record = self.pipeline(cleanup_error=True)
        self.assertEqual(code, 1)
        self.assertEqual(len(seen), 1)
        self.assertEqual(record["total_usage"], {"tokens": 10, "requests": 1, "reported_cost": 0.1})
        self.assertEqual(record["status"], "cleanup-required")
        self.assertFalse(record["usage_complete"])
        self.assertIsNotNone(record["active_run_id"])
        self.assertTrue((self.root / ".agent-runs/supervisor.lock").exists())
        child = json.loads((self.root / ".agent-runs" / record["active_run_id"] / "result.json").read_text())
        self.assertFalse(child["stages"][-1]["returned"])
        self.assertEqual(child["stages"][-1]["tokens"], 10)
        with patch("supervisor.execute") as run, self.assertRaises(RunError):
            run_batch(self.args)
        run.assert_not_called()

    def test_gate_interrupt_never_repairs_or_dispatches_unrelated_task(self):
        self.queue([task("T009"), task("T001")])
        self.args.repairs = 1
        code, seen, record = self.pipeline(cancel_gate=True)
        self.assertEqual(code, 1)
        self.assertEqual(len(seen), 1)
        self.assertEqual(record["total_usage"]["tokens"], 10)
        self.assertEqual(record["status"], "interrupted")
        self.assertFalse(record["usage_complete"])
        self.assertEqual(record["runs"][0]["status"], "blocked")


class CleanupTests(unittest.TestCase):
    def test_already_absent_is_verified_even_when_rm_failed(self):
        for code in (0, 1):
            with patch("supervisor.subprocess.run", side_effect=[SimpleNamespace(returncode=code), SimpleNamespace(returncode=1, stderr="Error: No such object: fixture\n")]):
                s.remove_container("fixture")

    def test_unknown_or_present_container_retains_lease(self):
        for result in (SimpleNamespace(returncode=0, stderr=""), SimpleNamespace(returncode=1, stderr="Cannot connect to Docker daemon")):
            with tempfile.TemporaryDirectory() as directory:
                lock = Path(directory) / "supervisor.lock"
                with s.lease(lock, "fixture"), patch("supervisor.subprocess.run", side_effect=[SimpleNamespace(returncode=1), result]):
                    with self.assertRaises(s.CleanupError):
                        s.remove_container("fixture")
                self.assertTrue(lock.exists())
                self.assertTrue(json.loads(lock.read_text())["cleanup_required"])

    def test_timeout_and_credential_deletion_failure_retain_lease(self):
        for resource in ("container", "credentials"):
            with tempfile.TemporaryDirectory() as directory:
                lock = Path(directory) / "supervisor.lock"
                credentials = Path(directory) / "credentials"
                credentials.mkdir()
                with s.lease(lock, "fixture"):
                    if resource == "container":
                        with patch("supervisor.subprocess.run", side_effect=subprocess.TimeoutExpired("docker", 30)), self.assertRaises(s.CleanupError):
                            s.remove_container("fixture")
                    else:
                        with patch("supervisor.shutil.rmtree", side_effect=OSError("deletion failed")), self.assertRaises(s.CleanupError):
                            s.remove_credentials(credentials)
                self.assertTrue(lock.exists())


class RecoveryTests(unittest.TestCase):
    def test_stable_control_lock_serializes_recovery_and_new_controller(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory); runs = root / ".agent-runs"; lock = runs / "supervisor.lock"
            s.atomic_json(lock, {"pid": 999999, "run_id": "abandoned", "kind": "task"})
            script = "import sys;from pathlib import Path;sys.path.insert(0,sys.argv[1]);import supervisor as s\ntry:s.recover(Path(sys.argv[2]))\nexcept s.RunError as e:print(e);sys.exit(7)"
            with s.control_lock(runs / "supervisor.guard"):
                process = subprocess.run([sys.executable, "-c", script, str(Path(s.__file__).parent), str(root)], capture_output=True, text=True, timeout=15)
                self.assertEqual(process.returncode, 7, process.stderr)
                self.assertIn("control lock held", process.stdout)
                with self.assertRaises(RunError):
                    with s.lease(lock, "too-early"):
                        self.fail("controller acquired while recovery owned the stable lock")
                lock.unlink()  # First recovery finishes while still exclusively guarded.
            with s.lease(lock, "new-owner"), patch("supervisor.remove_container") as remove:
                with self.assertRaisesRegex(RunError, "control lock held"):
                    s.recover(root)
                remove.assert_not_called()
                self.assertEqual(json.loads(lock.read_text())["run_id"], "new-owner")
            self.assertTrue((runs / "supervisor.guard").is_file())

    def test_failed_docker_recovery_keeps_lease_credentials_and_unfinished_state(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory); runs = root / ".agent-runs"
            s.atomic_json(runs / "supervisor.lock", {"pid": 999999, "run_id": "batch-one", "kind": "batch"})
            s.atomic_json(runs / "batch-one/result.json", {"kind": "batch", "status": "running", "active_run_id": "child", "runs": []})
            s.atomic_json(runs / "child/result.json", {"batch_id": "batch-one", "task_id": "T009", "status": "running"})
            (runs / "batch-one/credentials").mkdir()
            with patch("supervisor.process_alive", return_value=False), patch("supervisor.subprocess.run", side_effect=[SimpleNamespace(returncode=1), SimpleNamespace(returncode=1, stderr="Docker unavailable")]):
                with self.assertRaises(s.CleanupError):
                    s.recover(root)
            self.assertTrue((runs / "supervisor.lock").exists())
            self.assertTrue((runs / "batch-one/credentials").exists())
            self.assertEqual(json.loads((runs / "child/result.json").read_text())["status"], "running")
    def test_batch_crash_recovery_never_promotes_or_resumes(self):
        for status, finalized in (("integrating", False), ("integrated", True)):
            with self.subTest(status=status), tempfile.TemporaryDirectory() as temporary:
                root = Path(temporary); runs = root / ".agent-runs"
                s.atomic_json(runs / "supervisor.lock", {"pid": 999999, "run_id": "batch-one", "kind": "batch"})
                s.atomic_json(runs / "batch-one/result.json", {"kind": "batch", "active_run_id": "child", "runs": []})
                child = {"batch_id": "batch-one", "task_id": "T009", "status": status, "attempt": 0}
                if finalized: child["total_usage"] = {"tokens": 10, "requests": 1, "reported_cost": 0.1}
                s.atomic_json(runs / "child/result.json", child)
                s.atomic_json(runs / "state.json", {"tasks": {"T009": {"status": status}}})
                (runs / "batch-one/credentials").mkdir()
                (runs / "batch-one/credentials/auth.json").write_text("batch fixture secret")
                (runs / "child/credentials").mkdir()
                (runs / "child/credentials/auth.json").write_text("fixture secret")
                with patch("supervisor.process_alive", return_value=False), patch("supervisor.remove_container"), patch("supervisor.git", return_value="observed-head"):
                    s.recover(root)
                record = json.loads((runs / "batch-one/result.json").read_text())
                self.assertEqual(record["status"], "interrupted")
                state = json.loads((runs / "state.json").read_text())
                self.assertEqual(state["tasks"]["T009"]["status"], "integrated" if finalized else "interrupted")
                self.assertFalse((runs / "child/credentials").exists())
                self.assertFalse((runs / "batch-one/credentials").exists())
                self.assertFalse((runs / "supervisor.lock").exists())


if __name__ == "__main__":
    unittest.main()
