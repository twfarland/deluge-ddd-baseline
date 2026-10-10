"""Tests of planning checks only; intentionally require no Pi/model/toolchain."""

from copy import deepcopy
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
import runpy

from check_plan import validate_links, validate_queue


def queue():
    return {
        "schema_version": 1,
        "scope_profile": "official-core-4x",
        "baseline_revision": "2cd3091a",
        "tasks": [{
            "id": "T001", "title": "Example", "status": "pending",
            "depends_on": [], "deliverables": ["Target"],
            "acceptance": ["Test passes"], "scenarios": ["CORE-001"],
        }],
    }


class QueueTests(unittest.TestCase):
    def validate(self, data):
        return validate_queue(data, {"CORE-001"})

    def test_import_at_shallow_trusted_mount_does_not_resolve_repo_root(self):
        module = Path(__file__).with_name("check_plan.py")
        with patch("pathlib.Path.resolve", return_value=Path("/trusted/check_plan.py")):
            exported = runpy.run_path(str(module))
        self.assertIn("validate_queue", exported)

    def test_valid_queue(self):
        self.assertEqual(self.validate(queue()), [])

    def test_duplicate_id(self):
        data = queue()
        data["tasks"].append(deepcopy(data["tasks"][0]))
        self.assertTrue(any("duplicate task" in x for x in self.validate(data)))

    def test_unknown_dependency_and_scenario(self):
        data = queue()
        data["tasks"][0]["depends_on"] = ["T999"]
        data["tasks"][0]["scenarios"] = ["CORE-999"]
        errors = self.validate(data)
        self.assertTrue(any("unknown dependency" in x for x in errors))
        self.assertTrue(any("unknown scenario" in x for x in errors))

    def test_cycle(self):
        data = queue()
        second = deepcopy(data["tasks"][0])
        second.update(id="T002", depends_on=["T001"])
        data["tasks"][0]["depends_on"] = ["T002"]
        data["tasks"].append(second)
        self.assertTrue(any("cycle" in x for x in self.validate(data)))

    def test_self_dependency(self):
        data = queue()
        data["tasks"][0]["depends_on"] = ["T001"]
        self.assertTrue(any("itself" in x for x in self.validate(data)))

    def test_missing_acceptance(self):
        data = queue()
        data["tasks"][0]["acceptance"] = []
        self.assertTrue(any("acceptance cannot be empty" in x for x in self.validate(data)))

    def test_malformed_field_types_do_not_crash(self):
        for field in ("depends_on", "deliverables", "acceptance", "scenarios", "status"):
            with self.subTest(field=field):
                data = queue()
                data["tasks"][0][field] = {"unexpected": "value"}
                self.assertTrue(self.validate(data))
        self.assertTrue(self.validate([]))

    def test_duplicate_list_entry(self):
        data = queue()
        data["tasks"][0]["acceptance"] *= 2
        self.assertTrue(any("duplicate acceptance" in x for x in self.validate(data)))


class LinkTests(unittest.TestCase):
    def test_relative_link_and_external_link(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            (root / "target.md").write_text("target", encoding="utf-8")
            source = root / "source.md"
            source.write_text("[ok](target.md#heading) [web](https://pi.dev/) [self](#h)", encoding="utf-8")
            self.assertEqual(validate_links(root, [source]), [])

    def test_missing_and_escaping_links(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            source = root / "source.md"
            source.write_text("[missing](missing.md) [escape](../outside.md)", encoding="utf-8")
            errors = validate_links(root, [source])
            self.assertTrue(any("missing link" in x for x in errors))
            self.assertTrue(any("escapes repository" in x for x in errors))


if __name__ == "__main__":
    unittest.main()
