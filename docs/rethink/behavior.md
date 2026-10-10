# From manual to executable behavior

## Why the manual matters

Yes: the official guidebook is an excellent source of UX contracts and musical edge cases. Code explains implementation; the manual helps explain what a user thinks the device does. Use both, but do not let current community behavior silently redefine the original instrument.

The guidebook also prevents simplistic redesigns. It documents linked probability decisions, sustained drone notes, clip-specific cross-screen scope, and song/preset differences. A conventional piano-roll model with independent note probabilities would miss these.

## Specification layers

1. **Gesture contract:** physical input + editor state → command; semantic pad/LED/display output.
2. **Editing contract:** command → valid musical change + undo result.
3. **Performance contract:** authored data + time/iteration/random inputs → ordered event trace.
4. **Audio contract:** events + patch/state → audio; deterministic fixed-point tests and documented floating tolerances.
5. **Persistence contract:** save/load/import → equivalent selected musical meaning.
6. **Device contract:** measured timing, SD/DMA behavior, actual MIDI/CV/audio/display output.

Most testing should happen below physical hardware. Semantic UI tests assert which pads are heads/tails and which command a gesture emits, not a screenshot for every font pixel. View mode, transport mode, selection and modifiers must all be represented in gesture fixtures.

## Initial source-linked scenario register

All entries below are **proposed specifications, not implemented tests**. PDF citations refer to OFFICIAL-OLED-4.1 in [sources.md](sources.md). Add exact test paths/results as implemented.

| ID | Behavior / proposed test | Source and confidence |
|---|---|---|
| CORE-001 | Step entry creates a pitched note; toggling the head removes it; undo/redo restores semantic state | PDF 46 / printed 40, step recording; explicit |
| CORE-002 | Synth/kit preset save excludes note patterns; project save preserves them | PDF 46–47 / printed 40–41; explicit |
| CORE-003 | Holding start/end pads creates one note with head/tail rendering, not a series of onsets | PDF 46, 54 / printed 40, 48; explicit |
| CORE-004 | A full-clip drone sounds continuously across loop boundaries, without retrigger | PDF 54 / printed 48; explicit; note-off on stop needs a separate trace contract |
| CORE-005 | Horizontal clip shift wraps positions and moves notes/automation by zoom-dependent steps | PDF 55 / printed 49; explicit; exact tail/automation wrap cases need characterization |
| CORE-006 | Cross-screen edit repeats in corresponding hidden regions, captures its activation interval, and is clip-specific | PDF 68–69 / printed 62–63; explicit interval lock; behavior after changing zoom corroborated by community sequencer text |
| CORE-007 | Same-onset probabilities totaling 100 select exactly one participating note | PDF 70 / printed 64; explicit; membership/exclusion and precedence need oracle investigation |
| CORE-008 | A latched probability condition follows the relevant previous equivalent outcome | PDF 70 / printed 64; explicit; reset/history scope is unspecified |
| CORE-009 | An N-of-M condition fires on selected iterations; multiplying a clip may adjust iteration data to preserve the musical result | PDF 67, 71 / printed 61, 65; explicit intent; transformation details need characterization |
| CORE-010 | Delete/copy/paste automation acts on the selected parameter/time region and is reversible; original stutter is not automatable | PDF 75 / printed 69; explicit; reject community-expanded stutter parity |
| CORE-011 | Euclidean row generation uses event count, row length and rotation; rows can have different lengths | PDF 76–77 / printed 70–71; explicit; particular rotation convention needs reference trace |
| CORE-012 | Editing a normal step while stopped may audition; editing while playing should not add unsolicited audition | Community sequencer explanatory text; original-manual corroboration pending |
| CORE-013 | Switching visible view does not itself replace the running playback mode; restart selects the mode according to view | Community playback document; official corroboration pending |
| CORE-014 | Original probability/iteration representation does not imply community c1.3 combined probability + iteration + fill semantics | Community feature/sequencer delta; verify original condition alternatives |

## Test case record

Each implemented case should contain:

- Stable ID and selected scope profile (`official-core-4x`).
- Source version, section and PDF/printed page, or explicit inference label.
- Initial composition, editor, transport and media state.
- Actions/virtual time advances, fixed RNG stream if relevant.
- Expected musical state, semantic UI response and/or event trace.
- Unspecified/ambiguous details with chosen policy and rationale.
- Test executable/path, result, environment and exact revision.

Do not copy the guidebook wholesale into fixtures. Describe cases independently. A manual scenario is not executable coverage until a test exists and runs.

## Properties and metamorphic checks

- Edit + undo restores semantic composition; redo restores edited state.
- Rotating by one complete loop restores event positions (subject to a defined automation policy).
- Splitting a render/schedule interval into adjacent windows produces the same event trace as one window; use `[begin, end)` consistently.
- Serialization/import preserves selected musical semantics, not pointer addresses or irrelevant editor state.
- Same-onset exclusive probability groups emit one event for every supplied random decision.
- Changing current zoom does not mutate an already captured cross-screen interval.
- Domain boundary validation rejects invalid IDs/channels/durations without partial mutation.
- Full-loop articulation stays active across successive windows until a defined release/stop condition.

Use seeded/scripted RNG; avoid tests that occasionally fail based on probability. Correlation properties are stronger than checking an approximate average distribution.

## Baseline policy

Keep separate result groups: legacy regression, official behavioral intent, replacement-core tests, integration and physical hardware. A characterization of a legacy bug is not a normative spec. If official intent and current behavior disagree, record a fork decision and test the chosen result.

Historical Windows host evidence: six spec drivers passed; full unit build blocked locally by GCC 13 `<print>` support. The [T001 legacy baseline ledger](baseline-t001.md) now records all nine existing Linux host CTest entries passing with GCC/libstdc++ 14, including UnitTests and the two 32-bit memory/pointer targets. ARM numerical tests remain not-run; debug/release firmware configuration was blocked by the missing DBT v22 toolchain, with compilation not-run. Representative official input fixtures and hardware evidence remain separate future work. Coverage numbers must state which targets were instrumented; T001 did not instrument coverage or implement this scenario register.

## Hardware uncertainty without supervision

The agent should complete host work and report `hardware-unverified`, not block on requests for button presses. Avoid automated device flashing. Once a meaningful software milestone exists, an optional batched bench session can confirm clock jitter, underruns, dense streaming, recording, both displays and power/storage failure behavior. Host tests cannot certify these properties.
