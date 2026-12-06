# Domain architecture proposal

Status: deliberate redesign hypothesis. Validate against official behavior; existing classes are evidence, not the target model.

## Three models, three lifecycles

1. **Composition:** authored musical intent; survives stop/start and serialization.
2. **Performance:** a running interpretation; owns transport, launches, iteration, randomness and sounding-event state.
3. **Device realization:** samples, voices, DMA, SD, MIDI/CV and physical interaction.

Editor selection belongs to interaction, not composition. Loaded clusters belong to media, not a patch. Voices belong to synthesis, not a saved song. View changes do not inherently change the running playback mode.

## Ubiquitous language

| Term | Meaning |
|---|---|
| Project/Song | Authored composition plus references/settings; not a global service object |
| Track | Musical output lane with compatible clip definitions; instrument identity and clip parameter scope require validation |
| Clip definition | Authored sequence or audio region with loop rules and clip-level parameters |
| Arrangement region | Placement of a clip definition on an arrangement timeline |
| Playing clip instance | Runtime cursor/iteration/launch state for a definition |
| Note event | Musical onset, duration, pitch/drum target, velocity and condition |
| Sustained loop note | A full-loop/drone articulation that does not retrigger at every loop |
| Automation lane | Authored parameter changes independent of note existence |
| Patch definition | Authored synthesis configuration, not a running voice |
| Voice | Stateful synthesis instance consuming render resources |
| Sample asset | Stable identity/metadata; separate from file location and cached frames |
| Section | Group of launchable clips plus repetition/transition policy |
| Gesture | Physical/UI interaction interpreted into a command |
| Change set | Reversible musical mutation; not a saved view callback |
| Playback snapshot | Validated playback-oriented representation published at a defined boundary |

Use domain names even if the legacy mapping differs. Document a translation table when integrating; do not force new Track to inherit legacy Output.

## Contexts and ownership

| Context | Owns | Imports |
|---|---|---|
| Composition | Tracks, clip definitions, notes, automation, arrangements, sections | Small domain values/containers only |
| Editing | Commands, validation, change sets, undo transactions | Composition |
| Performance | Transport state, runtime clip instances, event scheduling/conditions | Read-only playback data and narrow time/random inputs |
| Synthesis | Patches, voices, modulation, render configuration/state | Audio/numerical values, sample access contract |
| Media | Asset identity, recording resources, cache/streaming policy | Byte/block access and scheduling contracts |
| Persistence | DTOs, codecs, validation, migration/import | Composition-facing construction API, byte source/sink |
| Interaction | Gestures, selection, view models, presentation | Application operations and read-only queries |
| Platform | RZA1/PIC/SD/DMA/cache/USB/display implementation | Contracts it implements |
| Application shell | Ownership/wiring, edit publication, load/save/record workflows | All necessary contexts; sole coordination point |

Editing can initially be an application layer over Composition. Persistence is an anti-corruption boundary for legacy formats. These are logical bounded contexts in one executable, not microservices.

## Aggregate hypotheses

- Clip enforces note/loop/automation consistency.
- Track enforces compatible clip membership and output assignment.
- Arrangement enforces region placement and defined overlap policy.
- Patch enforces valid synthesis configuration.
- Project coordinates identity/references but is not the gateway for every field access.

Do **not** assume all patch values belong to Track. The inspected community concepts describe clip-level base parameters and kit drum-level parameters; establish official inheritance/override semantics from manual + legacy fixtures before fixing ownership.

Cross-aggregate operations live in an application transaction. A published composition revision is consistent; playback does not observe half an edit.

## Types and invalid states

Distinct types for TickPosition, TickDuration, SampleFrame, DeviceTime, GridCoordinate, MidiChannel, ClipId, TrackId, AssetId and ParameterId. Checked boundary constructors for ranges and overflow. Compact representations are fine.

Clip kinds are explicit alternatives, not booleans plus unused fields. Playback has exclusive Session/Arrangement alternatives, but UI view and playback mode are independent.

Note conditions need musical semantics. Original probability has same-onset exclusivity/correlation and previous-outcome dependence. A simple `optional<Probability>` per note with independent RNG is insufficient. Model a deterministic `ConditionEvaluator` over a simultaneous-event group and explicit iteration/history/random state. Priority between rules must be sourced, not guessed.

Distinguish normal finite gate durations from sustained-loop articulation. Do not implement every loop boundary as an unconditional note-off + note-on: that violates documented drone behavior.

Cross-screen editing scope includes a captured repetition interval; changing current zoom must not implicitly change that interval. Whether this is persisted musical edit policy or editor metadata is an explicit ownership decision, not a reason to reintroduce display access into Clip.

## Data flow

```text
physical inputs → gesture interpreter → editing/transport command
                                        ↓
                       validated transaction / change set
                                        ↓
                       authored composition + revision
                                        ↓ compile/resolve
                       immutable playback snapshot
                                        ↓ publish at safe boundary
                       performance window → timed event batch
                                        ↓
                       synthesis / MIDI / CV adapters
```

Synthesis renders explicit state in caller-owned buffers. Functional style means explicit state/input/output and deterministic computation, not allocating new audio buffers each sample.

Begin publication with a simple single-threaded block-boundary swap and bounded ownership. If snapshots are large, use changed-clip rebuilds/pools, not full-project persistent copying. Specify snapshot lifetime, queued event references, active notes and old-voice behavior before adopting the mechanism on hardware.

## Worked first slice: enter a note, undo, play

1. Interaction maps `(pad, view mapping, modifiers)` to a semantic `ToggleNote` intent.
2. Editing validates target clip/pitch/time and derives changes; occupied tails are not automatically separate notes.
3. Apply atomically and record one undo transaction with preconditions/revision.
4. Stopped transport may issue an audition command; running transport does not emit unsolicited audition for ordinary step entry.
5. Recompile affected playback data and publish at a defined boundary.
6. Performance traverses a half-open window `[begin, end)`, emits deterministic events and retains sustained-note state across windows.
7. Undo restores musical state, then republishes. Selection/view refresh is a shell responsibility.

First acceptance trace: a one-bar clip edited on the host, undo/redo, two loops of events to a recording sink; window partitioning must not duplicate boundary events. Add drone and probability cases before claiming original sequencing coverage.

## Things to replace, not polish

- ModelStack → explicit aggregate operations, small contexts and playback/render views.
- currentSong/global services → shell ownership and dependency passing.
- Song/UI/storage mutual reach-through → application operations and adapters.
- Broad Sound hierarchy → patch definition, render config, voice state, allocator and renderer.
- File-format-driven domain → persistence DTO/import translation.
- Raw chains reaching through objects → intent-level operations where invariants exist.

Avoid universal contexts, event sourcing, a generic plugin bus, a new language, per-sample virtual dispatch and service-locator dependency injection.

## Enforcement

New host core targets must not import legacy GUI, RZA1, drivers, FatFs, storage-manager, global currentSong, or ModelStack. A deterministic include check is necessary but not sufficient: explicit dependency targets and tests must also show no link-time backdoors.

Domain code performs no filesystem/display/clock reads. Time and randomness are supplied. Renderer code has no unbounded allocation or I/O. Device adapters may be stateful and imperative.

## Architecture decisions (initial ADR register)

- A001: official 4.x scope, community parity excluded.
- A002: parallel replacement core; preserve legacy tree as bridge until replaced.
- A003: separate authored/performance/device models.
- A004: current-state aggregates + reversible changes; no event sourcing.
- A005: explicit deterministic event scheduling, seeded randomness, virtual time.
- A006: playback-ready representation; publication mechanism remains a measured hypothesis.
- A007: existing C++/C/assembly + Python tooling; no new general-purpose framework.
- A008: source-linked behavior over blindly matching current community code.
- A009: [initial portable pitched-clip invariants](core-t003.md): checked values, owned read-only authored notes, explicit finite/sustained articulation, half-open nonzero loops and documented collision rules. T003 is value-model coverage only, not performance/device acceptance.

- A010: [atomic semantic note editing and reversible snapshots](core-t004.md): explicit checked head/tail targets, local sequential staging, whole before/after values, semantic stale/wrong-identity checks and shell-owned history/effects. Worker tests executed in both ABIs; independent acceptance pending.

- A011: [owned forward virtual-time clip-instance scheduling](core-t005.md): checked 64-bit activation origin/cursor, half-open transactional windows, distinct finite-event ownership, sustained-loop state, deterministic releases before onsets, explicit stop/deactivate/restart and timeline horizon/overflow policies. Always-only host performance; publication/reconciliation and probability remain deferred. Worker tests executed in both ABIs; supervisor acceptance pending.

- A012: [functional authored-condition batches and transactional explicit-ticket playback](core-t006.md): per-instance absolute-tick grouping in pitched-lane/NoteId order, strictly-before-tick history snapshots, simultaneous direct/complement priority, zero-based clip iteration and exact caller-owned script consumption. Conditional sustains retry until sounding, then stop evaluating. Refines A011's NoteId-only ordering; supersedes its Always-only limitation, without adding publication, seek or independent rows. Worker two-ABI tests executed; supervisor acceptance pending.

- A013: [captured cross-screen metadata and owned repeated plans](core-t007.md): clip-keyed owned Disabled/Enabled editor scope, explicit activation span and resize normalization, checked full-snapshot planning/application, shell-supplied creation identities, ordinary T004 staging and one semantic undo. This pitched slice uses only clip loops and explicitly rejects enabled sustained-note repetition; persistence, independent row loops, UI/history and publication remain deferred. Worker two-ABI tests executed; supervisor acceptance pending.

- A014: [functional cursor-boundary active snapshot publication](core-t013.md): `publishClip` returns an owned replacement player and release batch under protected P015. Immutable Clip remains nonassignable; matching by NoteId preserves retained finite deadlines/sustained suppression, activation/origin/cursor/history, while rebuilding only future heads with checked arithmetic. Rejected cursor/identity/stale/stopped/resize/overflow inputs leave all inputs unchanged. Shell retires old ownership and applies the batch once. This implements host CORE-015 and partial CORE-004 publication release coverage, superseding only earlier publication-deferred statements; seek, resize, mute/rows, persistence, device adoption and bounded RT remain deferred. Worker results were independently corroborated by trusted fresh two-ABI gates: 87 tests / 5788 checks and both demos, 3/3 CTest entries per ABI. Read-only review accepted without findings; exact candidate `be5325e3` integrated. This is host acceptance, not a concurrent device swap or sink transaction.

- A015: [explicit finite forward scheduling and shell backpressure](core-t014.md): caller-owned `SchedulingLimits` cap per-call Off/On output, retained sounding ownership and processed distinct due ticks (including silent conditions). `scheduleBounded` enforces caps incrementally in private staging with typed atomic errors; entry oversize rejects even empty windows, releases free same-tick On slots, and only explicit caller prefix/larger-cap retries progress. Original schedule overloads remain unbounded host conveniences; stop/restart/publication are unchanged and not bounded. Worker GCC14 Debug 64/32-bit results: 105 tests / 6201 checks and all three demos, 4/4 CTest entries per ABI; corroborated by separate trusted fresh two-ABI gates and read-only review acceptance without findings, then exact-candidate integration at `b578b687`. P016 is fork policy, not total CPU/allocation/RT, sink transaction or hardware proof.

- A016: [owned prepared bounded playback and complete checked adoption](core-t015.md): preparation delegates to the actual bounded engine on a private player copy; immutable copy-only plans own complete before snapshot/runtime, replacement and actual batch/consumption. Adoption validates identity, complete authored value and complete runtime in that order, returning only an owned checked proposal. Equal restored values permit semantic ABA; no-op plans may repeat; advanced plans become stale. CoreHandoffPlay demonstrates a particular fixed-slot atomic nonthrowing shell refusal/retry and ownership swap with explicit script consumption. Worker GCC14 Debug 64/32-bit results: 119 tests / 6895 checks and all FOUR demos, 5/5 CTest entries each; corroborated by separate trusted fresh two-ABI gates, independent read-only acceptance without findings and exact-candidate integration at `a9efa3b5`. This is host allocating handoff, not arbitrary sink rollback, concurrent/one-shot ownership, allocation-free RT or hardware proof.

- A017: [isolated observed-ordinal allocation failures and enabled native sanitizers](core-t016.md): P018 introduces validation, not a production allocator or new runtime policy. A separate pinned-CppUTest binary intercepts standard new with allocation-free scoped counting/failure and matching cleanup; no intrusive headers or global core hooks. Eighteen selected owning calls sweep all 147 observed allocations per configuration, compare complete inputs, failed-live-block balance and immediate/sentinel control-equivalent retries. Trusted fresh normal 64/32-bit and native ASan/UBSan/LSan configurations retain 119 core tests / 6895 checks, add isolated 2 / 1530 and all four unchanged demos; actual tool controls establish enabled detection. Exact candidate `86812aed` integrated after independent read-only acceptance without findings; no production defect reproduced. Malloc-backed override limits allocation-family mismatch checking; live balance is replacement-new blocks, not arbitrary malloc/pools/bytes. 441 corpus failures are not all-input/branch/concurrency/OS-exhaustion coverage, RT or hardware proof.

- A018: [head-only forward transport reposition](core-t017.md) under readonly P019: a checked nonnegative unwrapped `MusicalPosition` and one default-zero runtime anchor separate musical phase/iteration from physical origin/cursor/event identity. Functional `repositionClip` proposes old-ownership releases and a fresh activation/history without tickets or immediate On; the existing scheduler and publication map both clocks with checked end/release/head horizons. Complete prepared runtime equality includes the anchor. Worker GCC14 Debug 64/32-bit seven-target runs and seven direct native sanitized binaries passed (133 core tests / 7208 checks, isolated 3 / 1652, 19 allocation reports / 153 actual failures per configuration). Corroborated by independent fresh two-ABI/seven-direct-sanitized trusted gates, read-only acceptance without findings and exact-candidate integration at `84154e5e`. All previous test/demo sources remain independent regressions. This allocating head-only host policy is not historical late-note chase/full seek parity, UI/rows/device/RT or hardware proof.

- A019: [bounded Always late-note resumption](core-t018.md) under P020: finite past-head occurrence range is computed directly, then finite event/sounding/occurrence capacities gate all growth. Optional musical occurrence metadata distinguishes overlapping resumed voices born at one physical tick, while old ordinary identities remain null. Complete release/guard equality carries metadata. Eligible conditional past tails reject explicitly instead of fabricated history; media phase/conditional/full historical chase deferred. Exact `bf7f046e` accepted independently with 142 / 7471 core, isolated 4 / 1910, eight normal/native sanitized binaries and 20 actual fixtures / 167 ordinal failures each; original sources retained. Timeout, closed-response accounting audit, explicit fresh seed/budget and acceptance are separately recorded.

- A020: [native authored codec](core-t019.md) under P021: fixed-width canonical little-endian bytes, checked factories and finite note/byte preallocation guards, independent golden/malformed/mutation corpus. Exact833d5ba9 accepted after moving NEW fault-test framework assertions outside armed scopes;149/99746core,6/1982allocation,nine targets/22reports/170faults. No runtime/editor/patch serialization, filesystem or official import/durability claim.

- A021: [rational sample clock](core-t020.md) under P022: distinct explicit checked rate/tempo/tick-scale/sample anchors; checked quotient/remainder arithmetic admits representable final results without naive multiplication overflow or drift. Owned event mapping preserves complete identities and original ordering when ticks collide at a sample. Exact1eb9e0c3 accepted independently,156/109983core,7/2010allocation,ten targets/23reports/171faults. No audible/device/clock-sync/RT claim. P023 offline renderer remains [blocked/unaccepted](core-t021-blocked.md); successful retained repair gates are not independent source acceptance.

- A022: **Vertical-slice pivot and early RT/toolchain/legacy de-risking.**
  - *Context:* T003–T020 proved a clean, heavily verified single-clip host kernel (~1.3k LOC) and reliable validation discipline, but left four compounding risks deferred to M4: (1) heap-allocating `std::vector` functional copies in the hot path versus RZ/A1 real-time/SRAM limits, (2) zero ARM/firmware compilation contact, (3) zero official 4.x XML song/preset import or legacy DSP adapter validation, and (4) excessive per-micro-feature process overhead that will not scale to full official 4.x breadth.
  - *Decision:* After resolving `T021`, stop single-clip M1 micro-slicing. Introduce an explicit allocation-free steady-state RT execution boundary (`T023`, verified with 0 observed allocations) and ARM cross-compile baseline (`T022`) *before* expanding to multi-track/kit/session (`T024`), official 4.x XML import (`T025`), and a real legacy DSP adapter vertical slice (`T026`). Size M2–M4 tasks as cohesive vertical slices that each produce an end-to-end executable proof, rather than one task per scalar policy.
  - *Alternatives:* (a) Continue single-clip M1 polish and defer RT/toolchain/legacy contact to M4 (rejected: maximizes late architectural rework); (b) abandon host-first isolation and hack directly inside legacy firmware (rejected: violates A002/A003 and loses determinism).
  - *Consequences:* `src/core` retains pure value semantics for authored Composition/Editing, while Performance/Audio gain an explicit caller-owned fixed-capacity RT step API alongside host conveniences. M2–M4 tasks are larger but still bounded and independently gated.
  - *Validating experiments:* `T022` ARM build + footprint report; `T023` zero-allocation steady-state proof via `allocation_observer`; `T025`+`T026` importing and offline-rendering a real official 4.x song clip through an adapted legacy DSP path.

- A023: **Clip-versus-track patch parameter ownership ([T025](core-t025.md)).** Track owns the canonical base patch definition from `<instruments>/<sound>` or `<kit>/<soundSources>`. Clip-level `<params>`/`<modKnobs>` overrides in `<instrumentClip>` are preserved as an explicit optional clip-level override layer and diagnosed via `ClipPatchOverridePresent` rather than mutating the Track base patch.

- A024: **Layer 4/Layer 5 hardware split, `/DELUGE_DDD/` SD write sandbox, and lock-free SPSC ISR boundary ([Layer 4 Ledger](core-layer4-complete.md)).**
  - *Context:* Completing bare-metal `arm-none-eabi` compilation, composition-root wiring, SD card state-preservation safety, and automated pre-hardware QA does not require physical Deluge hardware, whereas RZ/A1L peripheral bring-up, 400 MHz WCET verification, manual QA, and deleting legacy `src/deluge/` require a physical unit.
  - *Decision:* Complete **Layer 4 (`T043`–`T047`)** in software with a real bare-metal `arm-none-eabi-g++` 14.2.1 RZ/A1L ELF link check, `DelugeApplicationShell` using a zero-allocation `SpscRing` main-loop→audio-ISR queue, `SdPathPolicy` enforcing read-only access to existing user `/SONGS`, `/SYNTHS`, `/KITS`, `/SAMPLES` and copy-on-write redirection of all writes/deletes into `/DELUGE_DDD/`, host `sd_backup.py` SHA-256 backup/verify/stage/restore CLI, `CoreLayer4Battery` 10,000-block soak, and manual QA scripts `00`–`04`. Carve out **Layer 5 (`T048`–`T050`)** strictly for physical on-Deluge driver bring-up, hardware QA execution, and post-QA legacy deletion.
  - *Consequences:* Existing user SD cards remain bit-for-bit protected during hardware trials; hardware timing stays honestly labeled `hardware-unverified` until `T049`.

Future decisions should state context, decision, alternatives, consequences and validating experiment. Revising an ADR is allowed; silently contradicting it is not.
