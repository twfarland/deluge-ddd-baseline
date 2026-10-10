"""Local, read-only research inputs and structural gates; not a musical oracle."""

import hashlib
import json
import re
from pathlib import Path
import shutil
import subprocess

MANUALS = {
    "OFFICIAL-NUMERIC-4.0": ("Deluge-Guidebook-4p0", "87604429a70f2f74bb2c2ccacfe5fa003d072acb6cc6cec6d79ed46f76cbdf39"),
    "OFFICIAL-OLED-4.1": ("Deluge-Guidebook-4p1-OLED", "436a5d208f2b274fa06ffaa922008fc7d010b13083ea6412e6ea038b93996e2c"),
}
HISTORICAL_FILES = (
    "InstrumentClip.cpp", "InstrumentClip.h", "NoteRow.cpp", "NoteRow.h",
    "InstrumentClipView.cpp", "InstrumentClipView.h", "playbackhandler.cpp",
    "playbackhandler.h", "definitions.h", "functions.cpp",
)
RESEARCH_SCENARIOS = {"CORE-004", "CORE-006", "CORE-007", "CORE-008", "CORE-009", "CORE-012", "CORE-013", "CORE-014"}


def digest(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def page_separated(path):
    text = Path(path).read_bytes()
    markers = re.findall(rb"(?m)^=== PDF PAGE (\d+) ===\r?$", text)
    return len(text) >= 10000 and (markers == [str(i).encode() for i in range(1, 339)] or text.count(b"\x0c") in (337, 338))


def prepare_inputs(root, context, manual_dir):
    if manual_dir is None:
        raise ValueError("T002 requires --research-dir containing the two official PDFs and extracted .txt files")
    destination = context / "research"
    destination.mkdir()
    entries = []
    for source_id, (stem, expected) in MANUALS.items():
        pdf, text = (Path(manual_dir) / (stem + suffix) for suffix in (".pdf", ".txt"))
        if pdf.is_symlink() or text.is_symlink() or digest(pdf) != expected:
            raise ValueError(f"official PDF identity mismatch: {source_id}")
        if not page_separated(text):
            raise ValueError(f"missing/page-unaware manual extraction: {source_id}")
        for path in (pdf, text):
            shutil.copyfile(path, destination / path.name)
            entries.append({"source_id": source_id, "file": path.name, "sha256": digest(destination / path.name)})
    commit = subprocess.check_output(["git", "-C", str(root), "rev-parse", "02b83d51^{commit}"], text=True).strip()
    for filename in HISTORICAL_FILES:
        path = destination / filename
        path.write_bytes(subprocess.check_output(["git", "-C", str(root), "show", f"{commit}:src/{filename}"]))
        entries.append({"source_id": "HISTORICAL-02b83d51", "file": filename, "sha256": digest(path),
                        "revision": commit, "repository_path": "src/" + filename})
    manifest = {"schema_version": 1, "historical_release_equivalence": "unverified", "entries": entries,
                "extraction_limitations": "Host-supplied page-separated text; diagrams/gestures are not certified by text extraction."}
    (destination / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    validate_inputs(destination)
    return digest(destination / "manifest.json")


def validate_inputs(directory):
    manifest = json.loads((directory / "manifest.json").read_text(encoding="utf-8"))
    expected_files = {stem + suffix for stem, _ in MANUALS.values() for suffix in (".pdf", ".txt")} | set(HISTORICAL_FILES)
    entries = manifest.get("entries", [])
    names = [entry.get("file") for entry in entries]
    if set(names) != expected_files or len(names) != len(expected_files):
        raise ValueError("missing/duplicate/unexpected research inputs")
    for entry in entries:
        path = directory / entry["file"]
        if path.is_symlink() or digest(path) != entry.get("sha256"):
            raise ValueError(f"research input digest mismatch: {path.name}")
    for source_id, (stem, expected) in MANUALS.items():
        if digest(directory / (stem + ".pdf")) != expected:
            raise ValueError(f"official PDF identity mismatch: {source_id}")
        if not page_separated(directory / (stem + ".txt")):
            raise ValueError(f"missing/page-unaware manual extraction: {source_id}")
    return manifest


def validate_contracts(data):
    if not isinstance(data, dict) or data.get("schema_version") != 1 or data.get("scope_profile") != "official-core-4x":
        raise ValueError("invalid sequencing contract schema/scope")
    if not isinstance(data.get("input_manifest_sha256"), str) or not re.fullmatch(r"[0-9a-f]{64}", data["input_manifest_sha256"]):
        raise ValueError("research input manifest SHA256 required")
    if data.get("historical_release_equivalence") != "unverified":
        raise ValueError("historical source release equivalence must remain unverified")
    scenarios = data.get("scenarios")
    if not isinstance(scenarios, list) or not all(isinstance(item, dict) for item in scenarios):
        raise ValueError("invalid research scenario records")
    ids = [item.get("id") for item in scenarios]
    if set(ids) != RESEARCH_SCENARIOS or len(ids) != len(RESEARCH_SCENARIOS):
        raise ValueError("missing/duplicate/unexpected research scenarios")
    sources = set(MANUALS) | {"HISTORICAL-02b83d51", "COMMUNITY-CHECKOUT"}
    for item in scenarios:
        for field in ("contract", "decision", "remaining_uncertainty", "test_intent"):
            if not isinstance(item.get(field), str) or not item[field].strip():
                raise ValueError(f"missing {field} for {item['id']}")
        citations = item.get("citations")
        if not isinstance(citations, list) or not citations:
            raise ValueError(f"missing citations for {item['id']}")
        for citation in citations:
            if not isinstance(citation, dict) or citation.get("source_id") not in sources or not isinstance(citation.get("locator"), str) or not citation["locator"].strip():
                raise ValueError(f"invalid citation for {item['id']}")
    # Structure/provenance only. Independent review must judge the interpretations.
