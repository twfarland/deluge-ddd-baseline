"""Held-out commissioning context mutations; structural gates are not semantic proof."""

from copy import deepcopy
from pathlib import Path
import tempfile
import unittest

from batch_gate import gate, validate_ledger
import supervisor as s


class CommissioningTests(unittest.TestCase):
    def fixture(self, successor=False):
        previous = [{"task_id": "T011", "run_id": "first", "status": "integrated", "head": "new-base"}] if successor else []
        context = {"task_id": "T012" if successor else "T011", "batch_id": "batch-one",
                   "ordinal": len(previous) + 1, "base": "new-base", "previous_runs": previous}
        ledger = {**deepcopy(context), "checks": [{"command": "python -m unittest", "status": "passed", "evidence": "synthetic fixture"}],
                  "limitations": ["No runtime or firmware claim."]}
        return ledger, context

    def test_first_and_successor(self):
        for successor in (False, True):
            ledger, context = self.fixture(successor)
            validate_ledger(ledger, context)

    def test_context_is_exact_and_boolean_not_ordinal(self):
        for key, value in (("batch_id", "other"), ("base", "old"), ("ordinal", True), ("previous_runs", [{}])):
            ledger, context = self.fixture()
            ledger[key] = value
            with self.subTest(key=key), self.assertRaises(ValueError):
                validate_ledger(ledger, context)

    def test_successor_needs_predecessor_and_current_base(self):
        for mutation in ("missing", "stale"):
            ledger, context = self.fixture(True)
            context["previous_runs"][0]["task_id" if mutation == "missing" else "head"] = "wrong"
            ledger["previous_runs"] = deepcopy(context["previous_runs"])
            with self.subTest(mutation=mutation), self.assertRaises(ValueError):
                validate_ledger(ledger, context)

    def test_checks_and_limits_cannot_be_empty_or_unsupported(self):
        for key, value in (("checks", []), ("checks", [{"status": "accepted"}]), ("limitations", []), ("limitations", [""])):
            ledger, context = self.fixture()
            ledger[key] = value
            with self.subTest(key=key), self.assertRaises(ValueError):
                validate_ledger(ledger, context)

    def test_real_git_documentation_boundary_rejects_unrelated_changes(self):
        for extra in (False, True):
            with self.subTest(extra=extra), tempfile.TemporaryDirectory() as directory:
                root = Path(directory)
                s.git(root, "init", "--quiet")
                s.git(root, "config", "user.name", "Profile fixture")
                s.git(root, "config", "user.email", "profile@localhost")
                (root / ".gitignore").write_text("/.agent-context/\n")
                s.git(root, "add", "--all")
                s.git(root, "commit", "--quiet", "-m", "base")
                ledger, context = self.fixture()
                s.atomic_json(root / ".agent-context/batch.json", context)
                plan = root / "docs/rethink"
                s.atomic_json(plan / "batch-t011.json", ledger)
                (plan / "batch-t011.md").write_text("Fixture commissioning summary")
                if extra:
                    (root / "unrelated.cpp").write_text("// unrelated scope\n")
                s.git(root, "add", "--all")
                s.git(root, "commit", "--quiet", "-m", "candidate")
                if extra:
                    with self.assertRaisesRegex(ValueError, "boundary"):
                        gate(root)
                else:
                    gate(root)


if __name__ == "__main__":
    unittest.main()
