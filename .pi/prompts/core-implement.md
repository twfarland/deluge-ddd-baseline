---
description: Implement one core-first fork task with source-linked acceptance evidence
argument-hint: "<task-id>"
---
Implement task $1 from docs/rethink/tasks.json. Read AGENTS.md and docs/rethink/README.md, scope.md, architecture.md, behavior.md and the relevant source citations. Check dependencies; if they are not satisfied, report blocked rather than pretending they exist.

This is a private aggressive redesign. Prefer a clean portable musical core over retaining community feature parity. Work on only the selected coherent task; record reversible decisions and continue without routine questions. Do not implement the whole roadmap.

Inspect actual code and build environment. Meet every acceptance criterion, add meaningful tests and execute relevant checks. Preserve existing tests; do not weaken gates to claim success. Do not mark queue tasks integrated, push, or flash hardware; the external supervisor owns integration/status. If no supervisor is running, state that explicitly.

Finish with: files changed, decisions/citations, tests and commands with statuses, exact revision/diff state, unmet acceptance, and hardware-unverified items. Separate verified evidence from expectations.
