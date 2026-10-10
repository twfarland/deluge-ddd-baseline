"""Offline supervisor commissioning: synthetic Pi streams, processes and real Git repos."""

import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time
from types import SimpleNamespace
import unittest
from unittest.mock import patch

from gates import EXPECTED_BASELINE_TESTS, validate_test_registration
from process import PiStream, RunError, run_process
from supervisor import apply_seed_patch, atomic_json, clean, container_args, execute, git, inspect_changes, integrate, lease, recover, select_task, validate_review


def usage(tokens=10, cost=0.1):
    return {"totalTokens": tokens, "cost": {"total": cost}}


def message(text="ok", reason="stop", tokens=10, cost=0.1):
    return {"role": "assistant", "stopReason": reason, "usage": usage(tokens, cost),
            "content": [{"type": "text", "text": text}]}


def complete(stream, text="ok", reason="stop", tokens=10, cost=0.1):
    stream.feed({"type": "message_start", "message": {"role": "assistant"}})
    stream.feed({"type": "message_end", "message": message(text, reason, tokens, cost)})
    stream.feed({"type": "agent_end"})
    stream.feed({"type": "agent_settled"})


class GateRegistrationTests(unittest.TestCase):
    def test_complete_legacy_suite_registration(self):
        validate_test_registration({"tests": [{"name": x} for x in sorted(EXPECTED_BASELINE_TESTS)]})

    def test_missing_or_duplicate_tests_do_not_pass(self):
        for tests in ([], [{"name": "UnitTests"}], [{"name": x} for x in EXPECTED_BASELINE_TESTS] + [{"name": "UnitTests"}]):
            with self.subTest(tests=tests), self.assertRaises(ValueError):
                validate_test_registration({"tests": tests})


class StreamTests(unittest.TestCase):
    def test_success(self):
        stream = PiStream(100, 4)
        complete(stream)
        self.assertEqual(stream.finish(0), "ok")

    def test_zero_exit_failed_assistant(self):
        for reason in ("error", "aborted", "length", "toolUse", "deferred"):
            with self.subTest(reason=reason):
                stream = PiStream(100, 4)
                complete(stream, reason=reason)
                with self.assertRaises(RunError):
                    stream.finish(0)

    def test_nonzero_process_exit(self):
        stream = PiStream(100, 4)
        complete(stream)
        with self.assertRaises(RunError):
            stream.finish(1)

    def test_agent_end_not_settled(self):
        stream = PiStream(100, 4)
        complete(stream)
        stream.feed({"type": "agent_start"})
        stream.feed({"type": "agent_end"})
        with self.assertRaisesRegex(RunError, "without agent_settled"):
            stream.finish(0)

    def test_recovery_after_error(self):
        stream = PiStream(100, 4)
        complete(stream, reason="error")
        stream.feed({"type": "agent_start"})
        complete(stream, text="recovered")
        self.assertEqual(stream.finish(0), "recovered")
        self.assertEqual(stream.requests, 2)

    def test_cumulative_usage_not_double_counted(self):
        stream = PiStream(100, 4)
        stream.feed({"type": "message_start", "message": {"role": "assistant"}})
        for count in (1, 2, 10):
            stream.feed({"type": "message_update", "usage": usage(count)})
        stream.feed({"type": "message_end", "message": message()})
        self.assertEqual(stream.tokens, 10)
        self.assertEqual(stream.partial_tokens, 0)
        self.assertAlmostEqual(stream.cost, 0.1)

    def test_nested_and_compaction_usage(self):
        stream = PiStream(100, 4)
        complete(stream)
        stream.feed({"type": "message_end", "message": {"role": "toolResult", "usage": usage(5)}})
        stream.feed({"type": "compaction_end", "result": {"usage": usage(7)}})
        stream.feed({"type": "entry_appended", "entry": {"type": "usage", "usage": usage(3)}})
        self.assertEqual(stream.tokens, 25)

    def test_unknown_cost_uses_explicit_token_fallback(self):
        stream = PiStream(100, 4, 1.0)
        complete(stream, cost=0)
        self.assertFalse(stream.cost_known)
        self.assertEqual(stream.finish(0), "ok")
        with self.assertRaisesRegex(RunError, "token budget"):
            complete(stream, tokens=100, cost=0)

    def test_exhausted_budget_prevents_new_session(self):
        for tokens, requests in ((0, 1), (1, 0)):
            with self.assertRaises(RunError):
                PiStream(tokens, requests)

    def test_missing_usage_rejected(self):
        stream = PiStream(100, 4)
        broken = message()
        del broken["usage"]
        with self.assertRaisesRegex(RunError, "missing model usage"):
            stream.feed({"type": "message_end", "message": broken})

    def test_request_and_cost_limits(self):
        stream = PiStream(100, 1)
        complete(stream)
        with self.assertRaisesRegex(RunError, "request budget"):
            stream.feed({"type": "message_start", "message": {"role": "assistant"}})
        stream = PiStream(100, 4, 0.05)
        with self.assertRaisesRegex(RunError, "cost budget"):
            complete(stream)

    def test_invalid_event_and_usage(self):
        with self.assertRaises(RunError):
            PiStream(100, 4).feed([])
        for value in (-1, True, "10"):
            stream = PiStream(100, 4)
            with self.subTest(value=value), self.assertRaises(RunError):
                stream.feed({"type": "message_update", "usage": usage(value)})


class ProcessTests(unittest.TestCase):
    def run_fake(self, code, callback=None, timeout=5, max_bytes=1000000):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            result = run_process([sys.executable, "-c", code], root, root / "log", timeout, callback, max_bytes)
            return result.error, result.returncode, result.stdout.read_bytes(), result.stderr.read_bytes()

    def test_lf_framing_unicode_crlf_and_split_utf8(self):
        events = []
        data = json.dumps({"type": "x", "text": "a\u2028b\u2029c café"}, ensure_ascii=False).encode() + b"\r\n"
        code = f"import os; data={data!r}; [os.write(1,bytes([x])) for x in data]"
        error, status, _, _ = self.run_fake(code, events.append)
        self.assertIsNone(error)
        self.assertEqual(status, 0)
        self.assertEqual(len(events), 1)
        self.assertIn("café", events[0]["text"])

    def test_malformed_and_unterminated_json(self):
        for output in (b"not-json\n", b'{"type":"x"}'):
            error, _, _, _ = self.run_fake(f"import os; os.write(1,{output!r})", lambda event: None)
            self.assertIsNotNone(error)

    def test_stdout_and_stderr_pressure(self):
        error, status, stdout, stderr = self.run_fake(
            "import os; [(os.write(1,b'x'*4096),os.write(2,b'y'*4096)) for _ in range(80)]")
        self.assertIsNone(error)
        self.assertEqual(status, 0)
        self.assertEqual(len(stdout), 327680)
        self.assertEqual(len(stderr), 327680)

    def test_timeout(self):
        error, _, _, _ = self.run_fake("import time; time.sleep(30)", timeout=0.2)
        self.assertIn("timeout", error)

    def test_output_limit(self):
        error, _, _, _ = self.run_fake("import os; os.write(1,b'x'*2000)", max_bytes=1000)
        self.assertIn("output limit", error)

    def test_timeout_kills_descendant(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            sentinel = root / "escaped"
            child = f"import time,pathlib; time.sleep(1); pathlib.Path({str(sentinel)!r}).write_text('escaped')"
            code = f"import subprocess,sys,time; subprocess.Popen([sys.executable,'-c',{child!r}]); time.sleep(30)"
            result = run_process([sys.executable, "-c", code], root, root / "log", 0.2)
            self.assertIsNotNone(result.error)
            time.sleep(1.2)
            self.assertFalse(sentinel.exists())


class ReviewTests(unittest.TestCase):
    def review(self, **changes):
        review = {"task_id": "T009", "decision": "accept", "findings": [], "unverified": ["hardware"], "summary": "Meets commissioning scope"}
        review.update(changes)
        return json.dumps(review)

    def test_accept(self):
        self.assertEqual(validate_review(self.review(), "T009")["decision"], "accept")

    def test_bad_json_mismatch_and_significant_findings(self):
        cases = ["looks good", self.review(task_id="T001"), self.review(findings=[{"severity": "high", "path": "x", "reason": "wrong"}]), self.review(unverified="hardware")]
        for text in cases:
            with self.subTest(text=text), self.assertRaises(RunError):
                validate_review(text, "T009")


class GitTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name) / "repo"
        self.root.mkdir()
        git(self.root, "init", "--quiet")
        git(self.root, "config", "user.name", "Test")
        git(self.root, "config", "user.email", "test@localhost")
        (self.root / "base.txt").write_text("base", encoding="utf-8")
        (self.root / ".gitattributes").write_text("* text=auto eol=lf\n", encoding="utf-8")
        git(self.root, "add", "--all")
        git(self.root, "commit", "--quiet", "-m", "base")
        self.base = git(self.root, "rev-parse", "HEAD")

    def candidate(self):
        candidate = self.root.parent / "candidate"
        git(self.root, "clone", "--quiet", str(self.root), str(candidate))
        git(candidate, "config", "user.name", "Test")
        git(candidate, "config", "user.email", "test@localhost")
        (candidate / "new.txt").write_text("new", encoding="utf-8")
        git(candidate, "add", "--all")
        git(candidate, "commit", "--quiet", "-m", "candidate")
        return candidate, git(candidate, "rev-parse", "HEAD")

    def test_seed_patch_preserves_trailing_blank_context_and_binary_bytes(self):
        (self.root / "base.txt").write_bytes(b"one\ntwo\nthree\nfour\nfive\n\n")
        (self.root / "blob.bin").write_bytes(b"\x00old\xff")
        git(self.root, "add", "--all")
        git(self.root, "commit", "--quiet", "-m", "seed base")
        base = git(self.root, "rev-parse", "HEAD")
        candidate, _ = self.candidate()
        (candidate / "base.txt").write_bytes(b"one\nchanged\nthree\nfour\nfive\n\n")
        (candidate / "blob.bin").write_bytes(b"\x00new\xfe")
        git(candidate, "add", "--all")
        git(candidate, "commit", "--quiet", "-m", "seed change")
        head = git(candidate, "rev-parse", "HEAD")
        patch_path = self.root.parent / "seed.patch"
        apply_seed_patch(candidate, self.root, base, head, patch_path)
        self.assertEqual((self.root / "base.txt").read_text(), "one\nchanged\nthree\nfour\nfive\n\n")
        self.assertEqual((self.root / "blob.bin").read_bytes(), b"\x00new\xfe")
        self.assertEqual(patch_path.read_bytes(), subprocess.check_output(["git", "-C", str(candidate), "diff", "--binary", base, head]))

    def test_exact_fast_forward(self):
        candidate, head = self.candidate()
        integrate(self.root, candidate, self.base, head)
        self.assertEqual(git(self.root, "rev-parse", "HEAD"), head)
        self.assertTrue(clean(self.root))

    def test_stale_base_refused(self):
        candidate, head = self.candidate()
        (self.root / "base.txt").write_text("changed", encoding="utf-8")
        git(self.root, "commit", "--quiet", "-am", "advance")
        with self.assertRaisesRegex(RunError, "changed or is dirty"):
            integrate(self.root, candidate, self.base, head)
        self.assertFalse((self.root / "new.txt").exists())

    def test_dirty_integration_refused(self):
        candidate, head = self.candidate()
        (self.root / "untracked").write_text("dirty", encoding="utf-8")
        with self.assertRaises(RunError):
            integrate(self.root, candidate, self.base, head)

    def test_policy_tampering_rejected(self):
        (self.root / "AGENTS.md").write_text("disable gates", encoding="utf-8")
        with self.assertRaisesRegex(RunError, "protected"):
            inspect_changes(self.root, self.base)

    def test_git_attribute_filter_changes_rejected_before_staging(self):
        (self.root / ".gitattributes").write_text("* filter=unexpected", encoding="utf-8")
        with self.assertRaisesRegex(RunError, "protected Git attributes"):
            inspect_changes(self.root, self.base)
        self.assertEqual(git(self.root, "diff", "--cached", "--name-only"), "")

    def test_container_metadata_mounts_readonly(self):
        (self.root / ".agent-context").mkdir()
        argv = container_args("image", self.root, "test")
        mounts = [x for x in argv if "type=bind" in x]
        self.assertTrue(any("target=/workspace/.git,readonly" in x for x in mounts))
        self.assertTrue(any("target=/workspace/.agent-context,readonly" in x for x in mounts))
        self.assertFalse(any("docker.sock" in x for x in mounts))

    def test_removed_test_rejected(self):
        path = self.root / "tests/test.cpp"
        path.parent.mkdir()
        path.write_text("test", encoding="utf-8")
        git(self.root, "add", "--all")
        git(self.root, "commit", "--quiet", "-m", "test")
        base = git(self.root, "rev-parse", "HEAD")
        path.unlink()
        with self.assertRaisesRegex(RunError, "removed existing tests"):
            inspect_changes(self.root, base)

    def test_no_change_rejected(self):
        with self.assertRaisesRegex(RunError, "no tracked changes"):
            inspect_changes(self.root, self.base)

    def test_end_to_end_fake_worker_gates_review_and_integration(self):
        plan = self.root / "docs/rethink"
        plan.mkdir(parents=True)
        (plan / "behavior.md").write_text("spec", encoding="utf-8")
        atomic_json(plan / "tasks.json", {
            "schema_version": 1, "scope_profile": "official-core-4x", "baseline_revision": "12345678",
            "tasks": [{"id": "T009", "title": "Fixture", "status": "pending", "depends_on": [],
                       "deliverables": ["evidence"], "acceptance": ["checked"], "scenarios": []}],
        })
        (self.root / ".gitignore").write_text("/.agent-runs/\n", encoding="utf-8")
        git(self.root, "add", "--all")
        git(self.root, "commit", "--quiet", "-m", "queue")
        original_output = subprocess.check_output

        def image_or_git(argv, **kwargs):
            if argv[:3] == ["docker", "image", "inspect"]:
                return "sha256:fixture\n"
            return original_output(argv, **kwargs)

        def fake_container(argv, workspace, log, timeout, name, on_event=None):
            if name.endswith("implement"):
                (workspace / "result.md").write_text("implemented", encoding="utf-8")
                text = "fixture implementation"
            elif name.endswith("review"):
                text = json.dumps({"task_id": "T009", "decision": "accept", "findings": [],
                                   "unverified": ["hardware"], "summary": "Fixture gates accepted"})
            else:
                return run_process([sys.executable, "-c", "print('fixture gates')"], workspace, log, timeout)
            events = [{"type": "message_start", "message": {"role": "assistant"}},
                      {"type": "message_end", "message": message(text)}, {"type": "agent_settled"}]
            code = "import os; os.write(1," + repr(("\n".join(json.dumps(x) for x in events) + "\n").encode()) + ")"
            return run_process([sys.executable, "-c", code], workspace, log, timeout, on_event)

        args = SimpleNamespace(root=self.root, task="T009", command="run", image="fixture", provider="fixture",
                               model="fixture", max_tokens=100, max_requests=4, max_cost=1.0,
                               timeout=10, gate_timeout=10, repairs=0, thinking="off", integrate=True)
        with patch("supervisor.subprocess.check_output", side_effect=image_or_git), patch("supervisor.prepare_credentials"), patch("supervisor.run_container", side_effect=fake_container):
            self.assertEqual(execute(args), 0)
        state = json.loads((self.root / ".agent-runs/state.json").read_text())
        self.assertEqual(state["tasks"]["T009"]["status"], "integrated")
        self.assertEqual((self.root / "result.md").read_text(), "implemented")
        self.assertTrue(clean(self.root))


class StateTests(unittest.TestCase):
    def test_atomic_state_and_lease_collision_cleanup(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            path = root / "state.json"
            atomic_json(path, {"status": "running"})
            atomic_json(path, {"status": "accepted"})
            self.assertEqual(json.loads(path.read_text())["status"], "accepted")
            self.assertFalse(path.with_suffix(".json.tmp").exists())
            with lease(root / "lease", "one"):
                with self.assertRaises(RunError):
                    with lease(root / "lease", "two"):
                        pass
            self.assertFalse((root / "lease").exists())

    def test_recover_dead_run_without_auto_accepting_integration(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            runs = root / ".agent-runs"
            run = runs / "one"
            atomic_json(runs / "supervisor.lock", {"pid": 999999, "run_id": "one"})
            atomic_json(run / "result.json", {"task_id": "T009", "status": "integrating", "attempt": 0})
            atomic_json(runs / "state.json", {"tasks": {"T009": {"status": "integrating"}}})
            (run / "credentials").mkdir()
            (run / "credentials/auth.json").write_text("secret", encoding="utf-8")
            with patch("supervisor.process_alive", return_value=False), patch("supervisor.remove_container") as remove, patch("supervisor.git", return_value="candidate-sha"):
                recover(root)
            self.assertEqual(remove.call_count, 4)
            self.assertFalse((run / "credentials").exists())
            self.assertFalse((runs / "supervisor.lock").exists())
            self.assertEqual(json.loads((run / "result.json").read_text())["status"], "interrupted")
            self.assertEqual(json.loads((runs / "state.json").read_text())["tasks"]["T009"]["status"], "interrupted")

    def test_recover_active_pid_refused(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            atomic_json(root / ".agent-runs/supervisor.lock", {"pid": os.getpid(), "run_id": "one"})
            with patch("supervisor.process_alive", return_value=True), self.assertRaises(RunError):
                recover(root)

    def test_cross_screen_profile_waits_for_integrated_edits(self):
        queue = {"tasks": [{"id": "T007", "depends_on": ["T004"], "status": "pending"}]}
        with self.assertRaises(RunError):
            select_task(queue, {"tasks": {"T004": {"status": "accepted"}}})
        self.assertEqual(select_task(queue, {"tasks": {"T004": {"status": "integrated"}}})["id"], "T007")

    def test_condition_profile_requires_research_and_playback(self):
        queue = {"tasks": [{"id": "T006", "depends_on": ["T002", "T005"], "status": "pending"}]}
        state = {"tasks": {"T002": {"status": "integrated"}, "T005": {"status": "accepted"}}}
        with self.assertRaises(RunError):
            select_task(queue, state)
        state["tasks"]["T005"]["status"] = "integrated"
        self.assertEqual(select_task(queue, state)["id"], "T006")

    def test_edit_profile_waits_for_accepted_model(self):
        queue = {"tasks": [{"id": "T004", "depends_on": ["T003"], "status": "pending"}]}
        with self.assertRaises(RunError):
            select_task(queue, {"tasks": {"T003": {"status": "accepted"}}})
        self.assertEqual(select_task(queue, {"tasks": {"T003": {"status": "integrated"}}})["id"], "T004")

    def test_only_ready_profile_and_integrated_dependencies(self):
        queue = {"tasks": [{"id": "T009", "depends_on": ["T008"], "status": "pending"},
                            {"id": "T010", "depends_on": [], "status": "pending"}]}
        with self.assertRaises(RunError):
            select_task(queue, {"tasks": {}})
        state = {"tasks": {"T008": {"status": "integrated"}}}
        self.assertEqual(select_task(queue, state)["id"], "T009")
        state["tasks"]["T009"] = {"status": "blocked"}
        with self.assertRaises(RunError):
            select_task(queue, state)


if __name__ == "__main__":
    unittest.main()
