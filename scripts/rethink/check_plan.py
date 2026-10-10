#!/usr/bin/env python3
"""Offline consistency checks for the core-first plan; not firmware validation."""

import json
from pathlib import Path
import re
import sys

STATUSES = {"pending", "ready", "running", "validating", "reviewing", "accepted", "integrated", "retry", "blocked"}


def validate_queue(data, known_scenarios):
    errors = []
    if not isinstance(data, dict):
        return ["queue must be an object"]
    if data.get("schema_version") != 1:
        errors.append("unsupported schema_version")
    if data.get("scope_profile") != "official-core-4x":
        errors.append("unexpected scope_profile")
    if not re.fullmatch(r"[0-9a-f]{8,40}", str(data.get("baseline_revision", ""))):
        errors.append("baseline_revision must be a Git revision hash")
    tasks = data.get("tasks")
    if not isinstance(tasks, list) or not tasks:
        return errors + ["tasks must be a nonempty list"]
    by_id = {}
    for index, task in enumerate(tasks):
        if not isinstance(task, dict):
            errors.append(f"task {index} must be an object")
            continue
        task_id = task.get("id")
        if not isinstance(task_id, str) or not re.fullmatch(r"T\d{3}", task_id):
            errors.append(f"task {index} has invalid id")
            continue
        if task_id in by_id:
            errors.append(f"duplicate task {task_id}")
            continue
        by_id[task_id] = task
        if not isinstance(task.get("title"), str) or not task["title"].strip():
            errors.append(f"{task_id}: missing title")
        if not isinstance(task.get("status"), str) or task["status"] not in STATUSES:
            errors.append(f"{task_id}: invalid status")
        for field in ("depends_on", "deliverables", "acceptance", "scenarios"):
            value = task.get(field)
            if not isinstance(value, list) or not all(isinstance(x, str) and x.strip() for x in value):
                errors.append(f"{task_id}: {field} must be a list of nonempty strings")
            elif field in ("deliverables", "acceptance") and not value:
                errors.append(f"{task_id}: {field} cannot be empty")
            elif len(value) != len(set(value)):
                errors.append(f"{task_id}: duplicate {field} entry")

    edges = {}
    for task_id, task in by_id.items():
        deps = task.get("depends_on", [])
        deps = deps if isinstance(deps, list) else []
        deps = [x for x in deps if isinstance(x, str)]
        edges[task_id] = [x for x in deps if x in by_id]
        for dep in deps:
            if dep == task_id:
                errors.append(f"{task_id}: depends on itself")
            elif dep not in by_id:
                errors.append(f"{task_id}: unknown dependency {dep}")
        scenarios = task.get("scenarios", [])
        if isinstance(scenarios, list):
            for scenario in scenarios:
                if isinstance(scenario, str) and scenario not in known_scenarios:
                    errors.append(f"{task_id}: unknown scenario {scenario}")

    active, visited = set(), set()

    def visit(task_id):
        if task_id in active:
            errors.append(f"dependency cycle involving {task_id}")
            return
        if task_id in visited:
            return
        active.add(task_id)
        for dep in edges[task_id]:
            visit(dep)
        active.remove(task_id)
        visited.add(task_id)

    for task_id in edges:
        visit(task_id)
    return errors


def validate_links(root, paths):
    errors = []
    for path in paths:
        text = path.read_text(encoding="utf-8")
        for target in re.findall(r"\[[^\]]*\]\(([^)]+)\)", text):
            if "://" in target or target.startswith(("#", "mailto:")):
                continue
            target = target.split("#", 1)[0]
            resolved = (path.parent / target).resolve()
            if not resolved.is_relative_to(root.resolve()):
                errors.append(f"{path.name}: link escapes repository: {target}")
            elif not resolved.is_file():
                errors.append(f"{path.name}: missing link target: {target}")
    return errors


def main():
    root = Path(__file__).resolve().parents[2]
    plan = root / "docs/rethink"
    try:
        data = json.loads((plan / "tasks.json").read_text(encoding="utf-8"))
        behavior = (plan / "behavior.md").read_text(encoding="utf-8")
        scenarios = set(re.findall(r"\| (CORE-\d{3}) \|", behavior))
        errors = validate_queue(data, scenarios)
        errors += validate_links(root, sorted(plan.glob("*.md")))
        for name in ("core-implement", "core-review", "core-research"):
            path = root / f".pi/prompts/{name}.md"
            if not path.is_file():
                errors.append(f"missing prompt: {name}")
            elif not path.read_text(encoding="utf-8").startswith("---\n"):
                errors.append(f"prompt lacks frontmatter: {name}")
        if not (root / "AGENTS.md").is_file():
            errors.append("missing AGENTS.md")
    except (OSError, ValueError) as exc:
        print(f"Plan validation failed: {exc}", file=sys.stderr)
        return 1
    if errors:
        print("\n".join(errors), file=sys.stderr)
        return 1
    print(f"Plan consistent: {len(data['tasks'])} tasks, {len(scenarios)} scenario specifications.")
    print("This planning check does not validate firmware, executable behavior coverage, or the supervisor.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
