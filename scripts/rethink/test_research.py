"""Held-out malformed research fixtures and local input preparation tests."""

import hashlib
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

from research import HISTORICAL_FILES, RESEARCH_SCENARIOS, page_separated, prepare_inputs, validate_contracts, validate_inputs


def contracts():
    return {
        "schema_version": 1, "scope_profile": "official-core-4x",
        "historical_release_equivalence": "unverified", "input_manifest_sha256": "a" * 64,
        "scenarios": [{"id": identity, "contract": "Intent", "decision": "Explicit fork policy",
                       "remaining_uncertainty": "Device trace not observed", "test_intent": "Scripted event trace",
                       "citations": [{"source_id": "OFFICIAL-NUMERIC-4.0", "locator": "PDF 70 / printed 64"}]}
                      for identity in sorted(RESEARCH_SCENARIOS)],
    }


class ResearchTests(unittest.TestCase):
    def test_complete_structural_record(self):
        validate_contracts(contracts())

    def test_missing_duplicate_and_invented_scenarios_rejected(self):
        original = contracts()
        for items in ([], original["scenarios"][:-1], original["scenarios"] + [original["scenarios"][0]],
                      original["scenarios"][:-1] + [{**original["scenarios"][-1], "id": "CORE-999"}]):
            with self.subTest(items=items), self.assertRaises(ValueError):
                validate_contracts({**original, "scenarios": items})

    def test_false_release_equivalence_and_missing_identity_rejected(self):
        for changes in ({"historical_release_equivalence": "official-4.1.4"}, {"input_manifest_sha256": ""},
                        {"scope_profile": "community"}, {"schema_version": 2}):
            with self.subTest(changes=changes), self.assertRaises(ValueError):
                validate_contracts({**contracts(), **changes})

    def test_blank_policies_and_unsupported_citations_rejected(self):
        for field in ("contract", "decision", "remaining_uncertainty", "test_intent", "citations"):
            data = contracts()
            data["scenarios"][0][field] = [] if field == "citations" else " "
            with self.subTest(field=field), self.assertRaises(ValueError):
                validate_contracts(data)
        for citation in ({"source_id": "invented", "locator": "page 1"},
                         {"source_id": "OFFICIAL-NUMERIC-4.0", "locator": ""}):
            data = contracts()
            data["scenarios"][0]["citations"] = [citation]
            with self.assertRaises(ValueError):
                validate_contracts(data)

    def test_local_inputs_are_hashed_copied_and_tampering_detected(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            context, manuals = root / "context", root / "manuals"
            context.mkdir()
            manuals.mkdir()
            pdf = b"fixture PDF"
            (manuals / "guide.pdf").write_bytes(pdf)
            (manuals / "guide.txt").write_bytes((b"page body " * 10 + b"\x0c") * 338)
            identities = {"OFFICIAL-NUMERIC-4.0": ("guide", hashlib.sha256(pdf).hexdigest())}
            def git_output(argv, **kwargs):
                return "a" * 40 + "\n" if "rev-parse" in argv else b"// historical source\n"
            with patch("research.MANUALS", identities), patch("research.subprocess.check_output", side_effect=git_output):
                manifest_hash = prepare_inputs(root, context, manuals)
                manifest = validate_inputs(context / "research")
                self.assertEqual(len(manifest["entries"]), 2 + len(HISTORICAL_FILES))
                self.assertEqual(len(manifest_hash), 64)
                (manuals / "guide.txt").write_text("changed outside")
                validate_inputs(context / "research")
                (context / "research/NoteRow.cpp").write_text("tampered")
                with self.assertRaisesRegex(ValueError, "digest mismatch"):
                    validate_inputs(context / "research")

    def test_numbered_host_extraction_and_formfeeds(self):
        with tempfile.TemporaryDirectory() as temporary:
            text = Path(temporary) / "guide.txt"
            text.write_text("".join(f"=== PDF PAGE {i} ===\n" + "body " * 20 + "\n" for i in range(1, 339)))
            self.assertTrue(page_separated(text))
            text.write_text(text.read_text().replace("=== PDF PAGE 200 ===", "=== PDF PAGE 199 ==="))
            self.assertFalse(page_separated(text))
            text.write_bytes((b"body " * 20 + b"\x0c") * 338)
            self.assertTrue(page_separated(text))
            text.write_bytes(b"unseparated " * 3000)
            self.assertFalse(page_separated(text))

    def test_wrong_pdf_fails_before_git_extraction(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            context = root / "context"
            context.mkdir()
            (root / "guide.pdf").write_bytes(b"wrong")
            with patch("research.MANUALS", {"fixture": ("guide", "a" * 64)}), patch("research.subprocess.check_output") as git:
                with self.assertRaisesRegex(ValueError, "PDF identity mismatch"):
                    prepare_inputs(root, context, root)
                git.assert_not_called()


if __name__ == "__main__":
    unittest.main()
