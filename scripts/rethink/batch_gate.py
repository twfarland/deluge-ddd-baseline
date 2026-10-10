"""Structural commissioning gates, not proof of general scheduler correctness."""

import json
import subprocess


def validate_ledger(data, context):
    if not isinstance(data, dict) or not isinstance(context, dict):
        raise ValueError("invalid batch commissioning ledger/context")
    for key in ("task_id", "batch_id", "ordinal", "base", "previous_runs"):
        if key not in context or json.dumps(data.get(key), sort_keys=True, allow_nan=False) != json.dumps(context[key], sort_keys=True, allow_nan=False):
            raise ValueError(f"commissioning context mismatch: {key}")
    previous = context["previous_runs"]
    if not isinstance(previous, list) or context["ordinal"] != len(previous) + 1:
        raise ValueError("invalid commissioning ordinal")
    integrated = [item for item in previous if item.get("status") == "integrated"]
    if integrated and integrated[-1].get("head") != context["base"]:
        raise ValueError("commissioning base is not last integrated child")
    if context["task_id"] == "T012" and not any(item.get("task_id") == "T011" for item in integrated):
        raise ValueError("successor commissioning lacks accepted predecessor")
    checks = data.get("checks")
    if not isinstance(checks, list) or not checks:
        raise ValueError("missing commissioning checks")
    for check in checks:
        if not isinstance(check, dict) or check.get("status") not in {"passed", "failed", "not-run", "blocked"}:
            raise ValueError("invalid commissioning check")
        if not all(isinstance(check.get(key), str) and check[key].strip() for key in ("command", "evidence")):
            raise ValueError("commissioning check needs command/evidence")
    limits = data.get("limitations")
    if not isinstance(limits, list) or not limits or not all(isinstance(x, str) and x.strip() for x in limits):
        raise ValueError("missing commissioning limitations")


def gate(root):
    context = json.loads((root / ".agent-context/batch.json").read_text(encoding="utf-8"))
    identity = context.get("task_id")
    if identity not in {"T011", "T012"}:
        raise ValueError("invalid batch commissioning task")
    stem = "batch-" + identity.lower()
    path = root / "docs/rethink" / (stem + ".json")
    validate_ledger(json.loads(path.read_text(encoding="utf-8")), context)
    if not (path.with_suffix(".md")).is_file():
        raise ValueError("missing commissioning summary")
    changes = subprocess.check_output(["git", "diff", "HEAD^", "HEAD", "--name-only"], cwd=root, text=True).splitlines()
    allowed = {"docs/rethink/" + stem + extension for extension in (".json", ".md")}
    if not set(changes).issubset(allowed):
        raise ValueError("commissioning modified files outside its documentation boundary")
    print("Batch commissioning context/ledger/boundary checked; independent review judges scheduler claims.", flush=True)
