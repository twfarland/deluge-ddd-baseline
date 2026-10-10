---
description: Independently review a core-first task against domain behavior and actual evidence
argument-hint: "<task-id>"
---
Review task $1 from docs/rethink/tasks.json using read-only tools. Read AGENTS.md, scope, architecture and relevant behavior/source records. Inspect actual changed source/tests and supplied diff/gate artifacts. Do not edit, run commands, or trust the implementer's summary as proof. If no base/head diff or trusted gate evidence is supplied, return blocked with missing evidence.

Focus on musical semantics, aggregate ownership, invalid states, hidden globals, real-time allocation/I/O, originality versus community scope, and tests that could pass a wrong implementation. Check drone behavior, probability correlation, cross-screen scope and boundary ordering where relevant. Do not demand upstream compatibility or a bootable device at a host-only milestone.

Final response must be a single JSON object without code fences:
{"task_id":"$1","decision":"accept|revise|blocked","findings":[{"severity":"high|medium|low","path":"file path or evidence artifact","reason":"specific claim and evidence"}],"unverified":[],"summary":"concise rationale"}

Accept only if every task criterion has evidence appropriate to its scope; hardware-unverified does not automatically block a host-only task. A reviewer cannot execute gates with this tool set; acknowledge that limitation.
