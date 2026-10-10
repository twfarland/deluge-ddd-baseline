# Deluge firmware: architecture, hardware, and correctness review

## Scope and confidence

Reviewed checkout `2cd3091a` (main application version in CMake: 1.3.0). This is an initial, targeted review, not a complete audit of the roughly 182,000 lines of `src/deluge/*.cpp` (including generated/lookup-table data). No firmware behavior was changed.

Four review tracks were used: hardware/real-time, architecture/domain, correctness, and testing/refactoring. The session had no independent subagent facility; these are separate review lenses, not independent reviewers.

Evidence came from source inspection, build configuration, CI, local test execution, and fetching the official product page and community development pages. Findings below distinguish definite source defects from runtime risks. No physical Deluge or ARM emulator tests were run.

## Executive recommendation

Improve architecture **incrementally through tested behavior slices**, not by first reorganizing the whole firmware. The existing domain vocabulary and directories are useful. The problem is dependency direction, ownership, implicit state, and side effects—not a shortage of folders or design patterns.

Best early work:

1. Add focused tests and fix JSON correctness defects.
2. Pin test dependencies and make test toolchain requirements explicit.
3. Extract an editing operation into a UI-independent, host-testable domain operation.
4. Introduce explicit types and small contexts at new boundaries.
5. Investigate ModelStack lifetime/alignment and interrupt communication as separate, carefully measured changes.

Avoid a whole-firmware rewrite, a generic service locator, a new language, a plugin framework, or replacing the scheduler/allocator while establishing the architecture.

## 1. Hardware and runtime mental model

### What the device is

The official product page describes a portable synth, sampler, and sequencer with a 16×8 RGB pad grid, internal audio synthesis/effects, SD sample streaming, external MIDI, CV/gate and clock connections, audio inputs/outputs, battery operation, and either classic numeric or newer OLED displays.

The repository README identifies:

- Renesas RZ/A1L, single Arm Cortex-A9 core at 400 MHz.
- 3 MB on-chip SRAM and 64 MB external SDRAM.
- A separate PIC for button handling.
- Numeric seven-segment or OLED display variants.
- Bare-metal C/C++/assembly; no general-purpose operating system.

Cortex-A9/NEON explains the architecture-specific DSP and assembly. The build uses C++23: this is substantially a C++ application, with C and assembly at low-level boundaries.

### Concrete source map

- `src/main.c`: pin multiplexing; MIDI UART at 31,250 baud; PIC UART; SD pins; timer/clock interrupt setup; entry into `deluge_main()`.
- `src/deluge/deluge.cpp`: application initialization, global coordination, task registration, user-input dispatch.
- `src/OSLikeStuff/`: cooperative task/scheduler and interrupt machinery. Bare metal does not mean absence of scheduling.
- `src/RZA1/`, `src/deluge/drivers/`: processor/peripheral implementation. There are overlapping legacy/new driver layers; consolidate only as specific boundaries are understood.
- `src/deluge/processing/engines/audio_engine.cpp`: render orchestration, voices, audio timing, MIDI/gate scheduling, sample-loading integration.
- `src/deluge/storage/audio/`, `storage/cluster/`: SD sample streaming and caching.
- `src/deluge/memory/`: allocation and memory-pressure behavior.
- `linker_script_rz_a1l.ld`: memory regions, placement, stacks, MMU table.

The linker declares SDRAM at `0x0C000000`, length `0x04000000` (64 MiB), and on-chip RAM at `0x20000000`, length `0x00300000` (3 MiB). Its inherited comments incorrectly mention 32 MB SDRAM / 10 MB internal RAM / RZ/A1H. Trust declarations and verified hardware information, not those stale comments. The application stack is 32 KiB; interrupt-mode stacks are separately declared.

### Why apparently inelegant code exists

`kSampleRate` is 44,100 Hz and the transmit buffer is 128 samples (`src/definitions*`). That is approximately **2.90 ms per 128-frame buffer**. Smaller processing windows and MIDI/gate deadlines also matter; 2.90 ms is not a universal allowance for every task.

CPU load, worst-case execution time, storage stalls, memory placement, cache/DMA coherency, interrupt priority and allocation failure all affect audible reliability. Average CPU usage alone is insufficient.

`AudioEngine::routineWithClusterLoading()` loads queued clusters and ensures audio work happens; call sites appear even in model/storage operations. Some long operations explicitly yield into time-sensitive processing. Treat those calls as **scheduling/reentrancy boundaries**, not gratuitous clutter to delete.

Immutability is useful for commands, settings snapshots and calculations. Persistent whole-song structures, copy-on-write audio buffers and allocation-heavy functional pipelines would usually be inappropriate. Stateful DSP can still be deterministic and isolated: explicit previous state + samples + parameters → next state + output, implemented with in-place buffers where necessary.

## 2. Architecture assessment

### Strengths worth preserving

- Recognizable musical domain: Song, Clip, NoteRow, Note, Scale, Instrument, Voice, automation and patching.
- Separate DSP, model, GUI, playback, storage and driver directories.
- Undo/consequence infrastructure provides an existing home for explicit editing operations.
- Examples of focused host-testable modules: musical scales, name comparison, iterance migration, clock-output scheduling.
- C++23 and existing `std::expected` usage permit safer boundary APIs without adding a framework.
- Existing host, 32-bit memory and ARM/QEMU test infrastructure.

### Main weaknesses

**Domain → UI/device dependencies.** `model/song/song.cpp` directly includes numerous GUI views, LEDs/display, MIDI, storage, allocator, audio engine and playback services. It is around 6,192 lines. The model is not an isolated domain core.

**Large multi-responsibility modules.** `instrument_clip_view.cpp` is around 8,047 lines; `sound.cpp` 5,039; `session_view.cpp` 4,966; `instrument_clip.cpp` 4,751; `note_row.cpp` 4,563. Line count is a hotspot indicator, not proof that each function is wrong. Splitting files without separating responsibilities will not solve this.

**Global context and temporal coupling.** `currentSong`, global views, playback handlers and storage services make prerequisites implicit. `deluge.cpp` can legitimately be a composition/orchestration shell, but core objects should not reach back into that shell.

**ModelStack trades argument plumbing for broad authority and unsafe representation.** Its typed stages express useful intent, but implementations cast the same storage to successively different types, mutate it through `const` methods, and permit null/inconsistent fields. Its own documentation describes the nested-call overwrite hazard. It is not equivalent to immutable typed context.

**Utilities can have presentation dependencies.** `util/string.cpp::fromNoteCode()` consults global `display->haveOLED()` to choose sharp notation. A caller-provided notation policy would separate calculation from hardware/presentation without virtual interfaces.

**Storage codecs mix parsing and device concerns.** JSON parsing includes audio/storage/hardware headers and is designed around FileReader buffers. Make byte reading/writing and codec logic separable before adding a large mocking apparatus.

### Pragmatic target architecture

```text
pads / MIDI / UI controllers
          |
          v
application operations (editing, transport, load/save orchestration)
          |
          v
musical domain + deterministic calculations
          |
          +-- narrow requirements: byte source/sink, clock, sample access,
              MIDI/CV output, allocation policy where actually necessary

composition root wires those requirements to:
RZA1/PIC/display/SD/USB adapters and real-time scheduling
```

Dependency inversion means the domain does not import the UI and hardware implementations. It does not require every operation to go through a virtual interface.

Use small value inputs, references, concrete policy parameters, callbacks or static polymorphism where appropriate. Place dynamic abstraction at coarse boundaries, not inside every sample loop.

Suggested responsibility boundaries:

- Musical editing: note/clip mutations, invariants, undo descriptions.
- Playback: transport and event scheduling.
- Synthesis: voices, modulation and DSP state.
- Sample resources: cache/residency/streaming policy.
- Persistence: codecs, migration, file operations.
- Presentation: input gestures, view models, display/pad rendering.

These are bounded responsibilities, not independently deployed services or necessarily new directory trees. A Song should maintain musical invariants, not own every firmware concern merely because those concerns touch the song.

### Applying the requested principles

- **SOLID:** separate editing, serialization, rendering and display responsibilities; invert concrete device dependencies at useful boundaries. Do not proliferate tiny classes just to satisfy an acronym.
- **Law of Demeter:** replace callers traversing Song → Clip → Output → internals with intent-level operations where invariants are involved. A short method wrapping an unchanged traversal is not sufficient.
- **Functional core / imperative shell:** first isolate calculations such as edit planning, scale mapping, event scheduling and migration. Keep the shell responsible for UI refresh, SD access, time, errors and command application.
- **Invalid states:** distinguish tick positions, durations, sample frames, MIDI channels, parameter IDs and stable clip IDs. Validate deserialized numbers before constructing valid domain objects. Avoid one global `int32_t` wrapper applied everywhere at once.
- **Immutability:** immutable operation inputs and narrow read-only views; explicit ownership for mutable playback/DSP state. `const` pointers alone do not provide immutability when implementations cast them away.
- **Short functions:** extract named responsibilities with explicit inputs/outputs. Do not split a hardware-critical loop just to meet an arbitrary line limit; check generated code and timing.
- **Simplicity:** retain C/C++/assembly and existing tooling. No extra architectural technology is necessary for these improvements.

## 3. Correctness findings

### A. Definite source defect: self-initialized loop variable

`src/deluge/model/model_stack.h:473`, `addDummySoundFlags()`:

```cpp
for (int32_t i = i; i < NUM_SOUND_FLAGS; i++)
```

This reads the indeterminate local `i`, instead of initializing it to zero. When `ALPHA_OR_BETA_VERSION` enables the block, behavior is undefined; initialization may be skipped or indexing may be invalid.

Change to `i = 0`, test initialization of every flag, and enable uninitialized-variable diagnostics. No external call sites for this helper were found in this checkout, so **the defect is definite but current user-visible exposure was not established**.

### B. Definite JSON codec defects: escaping and string decoding

`src/deluge/storage/JSONSerializer.cpp:134–150` writes string values verbatim between quotes. `writeTag()` has the same issue for quoted contents and keys are also written verbatim.

A value such as `a"b` produces invalid JSON; a literal backslash can produce unintended JSON escapes; control characters also require escaping. This is relevant to SysEx file operations: `smsysex.cpp` emits directory filenames and paths through these methods.

`JsonDeserializer::readAttributeValueString()` scans to the next quote through `readStringUntilChar()`, without respecting escaped quotes or decoding escapes. `readAttributeValue()` similarly uses a raw delimiter scan. The separate `unescape()` helper handles only a subset and does not solve value decoding; e.g. `\n` is not decoded to newline.

Create a paired streaming JSON string encoder/decoder and test quotes, backslashes, controls, empty strings, cluster-boundary splits, truncation and malformed escape input. Decide and document Unicode escape support rather than silently interpreting it incorrectly. This is a codec fix, not justification to adopt an allocation-heavy JSON library.

### C. Definite malformed output in hex-byte attribute method

`JSONSerializer.cpp:111–130`, `writeAttributeHexBytes()`, emits the name without JSON quotes:

```text
name:"0123"
```

JSON object keys must be quoted. Add an exact-output test and parse it with a standard host JSON implementation. The writer interface is used for DX7 patch bytes in `sound.cpp`; actual JSON-path exposure should be confirmed separately from the definite method defect.

### D. High-priority representation risk: ModelStack

`model_stack.h:300–473` casts raw memory and unrelated stage types and writes through them. Many callers allocate `char modelStackMemory[MODEL_STACK_MAX_SIZE]`, for example in `song.cpp` and `sound.cpp`.

Risks to investigate independently:

1. `char[]` does not explicitly guarantee alignment required by pointer-bearing objects.
2. Actual object lifetime and legal access across these distinct classes need scrutiny; matching layout is not automatically a C++ aliasing/lifetime guarantee.
3. Adding stages modifies caller storage through `const` methods.
4. Reusing the same storage for nested operations can overwrite a context needed by the caller.
5. Public nullable fields and separate noteRow/noteRowId setters allow inconsistent states.

Do not claim a reproduced target crash from this inspection. Begin with a correctly aligned owner and tests of nested context preservation; alignment alone does not resolve lifetime/aliasing. Prefer small, explicit by-value contexts at extracted boundaries, then measure target code/stack impact before migrating hot paths.

### E. Interrupt queue synchronization and overflow risk

`src/main.c:40–54` publishes trigger-clock timestamps and a received count from an ISR. `playback_handler.cpp:121–150` reads them in foreground processing. These shared fields are ordinary integers, and the queue has only four slots (`TRIGGER_CLOCK_INPUT_NUM_TIMES_STORED`).

No overflow policy is visible in this producer/consumer path: more than four unprocessed edges overwrite timestamps while the counts still imply old events remain. The foreground processes one queued edge per routine call. Very fast/noisy input or a processing stall can therefore corrupt event chronology.

The memory publication protocol is also not explicit. Ordinary variables, even naturally aligned word accesses, do not by themselves document compiler visibility or producer-before-publication ordering.

Create a tested single-producer/single-consumer clock queue with an explicit overflow policy and diagnostic counter. Select ISR-safe synchronization appropriate to this toolchain/processor: verified lock-free atomics, or a documented critical-section/platform primitive. `volatile` alone is not a complete synchronization protocol. Test count wraparound, overflow, ordering and bursts; then verify on hardware.

### F. Build/test reproducibility issues

- Both `tests/spec/CMakeLists.txt` and `tests/qemu/spec/CMakeLists.txt` fetch CppSpec from a moving `main.tar.gz`. Pin an immutable revision/hash.
- `tests/CMakeLists.txt` compares compiler ID to `"Gcc"`; CMake identifies GCC as `"GNU"`. Consequently MinGW GCC also takes the purported Windows/Clang-specific VisualCpp path. This happened in the local configure. Correct the condition according to supported toolchains; no resulting runtime crash was reproduced here.
- Spec include paths contain `32bit_unit_test/mocks` rather than `32bit_unit_tests/mocks`. Current specs build, but the path is nonexistent and misleading.
- Production globally enables `-ffast-math`; host tests use different flags. Numerical semantics can differ. Review whether fast-math should be scoped to justified DSP targets and add production-flag numerical tests.

## 4. Test coverage and validation

### What exists

- CppUTest host tests: scheduling, clocks, scales, LFOs, synchronization, naming, iterance migration, colors, notes state and related utilities.
- CppSpec tests: strings/semver/object pools/allocators and display animations.
- Linux 32-bit tests for memory and small pointers.
- ARMv7 QEMU tests for fixed-point behavior. These are Linux/ARM execution tests, **not a simulation of the Deluge board, DMA or peripherals**.
- USB MIDI integration scripts requiring external setup/hardware.
- Separate memmove fuzz target; not wired into the inspected main test workflow.
- CI runs host x86 and ARM/QEMU tracks.

### What I actually executed

Configured `tests/` out of tree using Windows MinGW GCC 13.1 and Ninja. Full build stopped at `tests/unit/scheduler_tests.cpp:8`: this local standard library lacks `<print>`. CI uses GCC 14; this does not establish that CI is failing.

Built `all_specs` separately and ran all six CTest spec drivers:

- object_pool_spec: passed
- rainfall_spec: passed
- semver_spec: passed
- starfield_spec: passed
- string_spec: passed
- tracking_allocator_spec: passed

No full UnitTests result, 32-bit allocator result, QEMU result, firmware build, sanitizer result or hardware timing result was obtained. Passing six drivers is not a coverage percentage or proof of firmware correctness.

### Gaps visible from test composition

The main host target compiles selected small modules and mocks rather than the whole application. Good unit isolation, but it does not adequately protect coupled editing/playback/storage workflows.

There is no JSON codec suite in the inspected default test targets, despite a device-facing SysEx use. Broader note editing/undo, song persistence and migration, allocation-failure behavior, sample-cache interactions and transport transitions need targeted coverage. No quantitative coverage report was obtained.

### Recommended strategy

1. **Characterization before extraction:** scripted commands against a small song, asserting notes/clips, transport state and undo/redo results.
2. **Domain properties:** sorted note positions; valid loop positions/durations; undo restores the prior musical state; migrations preserve intended musical meaning; stable serialization round-trips.
3. **Parser tests/fuzzing:** in-memory byte source/sink; lengths, EOF, malformed numbers/escapes, unknown fields, file versions and all buffer split points. Reject invalid data without partially mutating the live song.
4. **Failure injection:** allocation failure, full SD, read/write errors, missing sample, stale handles, removal during playback. Distinguish invalid input from unavailable resources.
5. **DSP regression:** impulse, silence, clipping/extremes, deterministic oscillator/filter/envelope outputs and spectral checks. Exact equality for fixed-point kernels; documented tolerances for floating-point/optimized variants.
6. **Production semantics:** retain 32-bit/ARM tests and add optimized builds. Host sanitizer runs for portable modules, with explicit handling of intentional fixed-point wraparound and target-specific memory code.
7. **Hardware bench:** both display types, MIDI/CV jitter, render worst-case time, audio underruns, cache/DMA behavior, dense automation, SD streaming while browsing/saving, memory pressure and clock bursts.

Track image/section sizes, maximum stack use, render latency distribution, worst-case render time, underrun count and allocator behavior for every real-time architectural change.

Do not add a third test framework. Prefer existing fixtures and gradually converge conventions if maintenance warrants it.

## 5. Refactoring roadmap

### Stage 0: establish a reliable baseline

Document the supported host compiler/library, pin dependencies, run CI-equivalent tests, collect representative song/save fixtures, and measure hardware performance. Add regression tests for the confirmed codec defects and flag initialization.

### Stage 1: low-risk seams

Extract JSON string codec logic from storage/device plumbing. Pass notation explicitly to note-name formatting. Improve narrow IDs/enums at these boundaries. Keep file formats and UX unchanged.

### Stage 2: one vertical editing slice

Choose note transpose or another bounded note edit—not the entire Song class. Inventory existing musical semantics, undo grouping, notifications and scheduling calls. Build a characterization test around the existing path.

Extract an operation accepting a narrow song/clip editing context and returning an explicit result/change description. UI controller handles gesture interpretation and refreshing; domain code enforces musical invariants; existing undo infrastructure records consequences. Playback invalidation remains explicit and is performed at the safe existing boundary.

Acceptance: behavior preserved, tests no longer require display/RZA1 mocks for the musical operation, no increased allocation in render paths, and unchanged measured timing/compatibility.

### Stage 3: replace broad implicit context gradually

At extracted boundaries, use small typed contexts instead of constructing universal ModelStacks. Avoid replacing one universal context with a giant dependency-injection object. Introduce stable handles only where delayed work or ownership makes raw pointers unsafe; no handle registry is needed for every synchronous call.

### Stage 4: separate persistence orchestration

Read/decode/validate/migrate before applying where memory permits. For large streaming files, use staged validation and explicit rollback/resource ownership rather than demanding a second complete song copy. Device adapters provide bytes and scheduling opportunities; codecs should not discover the UI or audio engine themselves.

### Stage 5: enforce useful boundaries

Create host-buildable targets for the extracted musical operations/codecs and add lightweight include-dependency checks. Initially forbid new GUI/RZA1/driver imports into these clean targets; do not try to outlaw every existing legacy dependency overnight.

Only split the largest files as their responsibilities become separate. Keep changes upstream-friendly: one concern per PR, compatibility fixtures, manual hardware test notes and measurable behavior/performance evidence.

## 6. What not to clean up blindly

- Yield/audio routine calls in long operations.
- Memory-section annotations, DMA alignment and cache operations.
- Fixed-point arithmetic, saturation and intentional wrapping.
- State machines whose sequencing encodes peripheral requirements.
- Allocation/culling policies necessary for graceful overload.
- Legacy file-format migration and both display variants.

Review these with domain/hardware evidence. An attractive abstraction that increases worst-case latency or breaks old songs is not an improvement.

## Sources and further reading

Fetched during review:

- Official product/features: https://synthstrom.com/product/deluge/
- Community development entry point reached from legacy additional-info URL: https://delugecommunity.com/development/deluge/additional_info/
- Contribution guidance: https://delugecommunity.com/development/deluge/guidelines/

Repository references:

- `README.md`, `CMakeLists.txt`, `linker_script_rz_a1l.ld`, `src/main.c`.
- `website/src/content/docs/development/deluge/guidelines.md` (also states both display variants, file compatibility and performance requirements).
- `tests/CMakeLists.txt`, `tests/unit/CMakeLists.txt`, `tests/spec/CMakeLists.txt`, `tests/qemu/`, `.github/workflows/tests.yml`.

Useful linked resources for the next hardware-focused pass (not independently verified in this review):

- Getting started: https://delugecommunity.com/development/deluge/getting_started/
- Repository wiki, linked by community docs: https://github.com/SynthstromAudible/DelugeFirmware/wiki
- Renesas RZ/A1L product and hardware manual: consult the exact part/manual revision before changing peripheral, cache/MMU or interrupt code.

The official product page's maximum polyphony figures are advertised workload-dependent capabilities, not performance acceptance thresholds for arbitrary patches or architectural changes.
