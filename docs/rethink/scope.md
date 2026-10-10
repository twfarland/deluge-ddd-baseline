# Scope: original musical core, not community feature parity

## Is there community cruft?

There is substantial additional surface area. The current `community_features.mdx` is 1,424 lines with many feature groups, and `RuntimeFeatureSettingType` declares 25 settings before `MaxElement`. A source search found 77 `runtimeFeatureSettings.` matches across 32 files at the reviewed checkout. These are indicators of optional behavior, **not a measurement of all added complexity**: many community changes are unconditional or live in other settings.

Examples documented as additions include session grid and performance views, automation/velocity editors, DX7 synthesis, extra envelopes/LFOs, granular/warbler effects, horizontal menus, layered shortcuts, MIDI follow/device definitions, pattern files, macros, and export workflows.

Calling all this cruft would be unfair. Relative to this fork's narrower goal it is **scope we need not inherit**. Some additions improve core behavior; some repair bugs; some are independent musical capabilities; some create alternative paths through an already complex UI. Separate those categories.

Turning off the 25 settings does not produce official firmware. Neither does deleting everything under a `community` directory: the code is interwoven.

## Provisional baseline

Target the official 4.x instrument, informed first by the official 4.1 OLED guidebook and later the 4.0 classic-display guidebook. The first open-source commit `02b83d51` is a historical reference, **not yet verified as exact 4.1.4 source**. Locate/verify an official-source revision if exact comparison is needed. Do not describe the current branch or the first commit as a verified official-release binary equivalent.

Do not rewind the working tree wholesale. Older source also contains architectural issues and loses community correctness/toolchain work. Build a replacement selected from musical behavior, not from commit age.

## Disposition vocabulary

- **Core:** original behavior to implement and test.
- **Retain infrastructure:** useful build, numerical, memory or correctness work; does not expand musical scope.
- **Defer:** potentially useful extension excluded from the initial replacement.
- **Drop:** optional UI/cosmetic/compatibility surface with no planned replacement requirement.
- **Investigate:** origin or exact semantics not verified; not permission to silently discard.

| Capability | Initial disposition | Notes |
|---|---|---|
| Note editing, velocity/length, copy/paste, undo/redo | Core | Includes scroll/zoom-dependent behavior and offscreen notes |
| Session row launching, sections, arranger | Core | View navigation is not transport mode switching |
| Original probability and iteration dependence | Core | Correlated/conditional selection, not independent coin flips |
| Original automation and modulation | Core | Domain data is not the community automation editor |
| Subtractive, original FM, wavetable, original effects | Core | Original FM is not the added DX7 engine |
| Synth/kit samples, multisampling, streaming, time stretch | Core | Stage delivery; not all needed for first host milestone |
| Audio clips, recording/resampling/live looping | Core | Explicit authored/runtime/media boundaries |
| MIDI/MPE, CV/gate, clock synchronization | Core | Original support remains even when new integrations are deferred |
| Euclidean sequencing, scales, original arpeggiator | Core | Official guidebook includes Euclidean sequencing |
| Song and synth/kit preset persistence | Core | Presets do not contain note patterns |
| OLED and numeric UI adapters | Core target | Start with semantic UI; physical classic details need sourcing |
| DX7 engine, new effects, additional LFO/envelope banks | Defer | Keep outside the first patch/render model |
| Session grid, performance view, song macros | Defer | Original session/arranger remains |
| Community automation/velocity/note-row editors | Defer | Retain underlying original edit/automation capabilities |
| MIDI follow, device definition files, third-party integration | Defer | Original MIDI is core |
| Pattern save/load and automated stem export | Defer | Ordinary song/preset save and recording remain core |
| Combined probability + iteration + fill semantics | Defer | Community docs explicitly identify changed c1.3 semantics |
| Horizontal menus, shortcut layering, favourites, screensavers | Drop from first replacement | Revisit UI affordances only after the core |
| Accessibility/display cosmetics and startup templates | Investigate/defer | Do not confuse helpful accessibility with an architectural defect |
| Bug fixes, compiler work, allocator/DSP improvements, tests | Retain selectively | Prove behavior and contracts; not automatic acceptance |
| SysEx file-management protocol | Defer as product feature | JSON defects remain worth recording; fixes are not first core milestone |

## De-scoping process

1. Inventory a feature's entry points, stored fields, runtime policy and DSP dependencies.
2. Map it to core/defer/drop/investigate with a source.
3. Do not add it to new schemas or controllers merely to satisfy legacy call signatures.
4. Bridge legacy behavior in an adapter while replacing the relevant context.
5. Delete a superseded legacy path once no selected-core behavior depends on it.

No forest of per-feature preprocessor flags in the clean core. Build-target composition and adapters should express absent capabilities. A community-file importer may reject unsupported capability fields with an explicit report rather than silently changing the song.

## Compatibility freedoms

New internal structures and a new native format are allowed. Import of representative official songs/presets is desirable. Universal community-file compatibility and round-tripping back to old firmware are non-goals. Preserve GPL/license notices and source provenance even for a private fork.
