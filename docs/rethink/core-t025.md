# T025: Official 4.x XML Song/Preset Importer and Verified Fixture Corpus

Status: **integrated** on `rethink/core-first` (satisfies `CORE-002`, `CORE-014` import diagnostics, and `CORE-026`).

## What was built

- `src/adapters/persistence/CMakeLists.txt`, `official_xml_importer.hpp`, `official_xml_importer.cpp` (`deluge::adapters::persistence`):
  - Zero-dependency, bounded-size/bounded-depth XML DTO parser and domain translator over a pure `std::string_view` byte-span boundary (zero filesystem discovery, zero legacy headers, zero coupling from `src/core` back to `src/adapters/persistence`).
  - `importOfficialSongXml(std::string_view)`: parses official 4.x `<song>` XML (`<instruments>`, `<sections>`, `<sessionClips>`, `<noteRows>`, 22-hex-char `noteDataWithLift` records) into validated `deluge::core::Project`, `Track`, `SynthClip`, `KitClip` (including independent per-row `length`), `KitRow`, and `Section` aggregates.
  - Official 4.x single-byte probability/iteration decoding (`0x14` = `Always`, `0x01..0x13` = `FreshPercent`, `0x81..0x93` = `LatchedPercent`, `21..55` = 35 official N-of-M `Iteration` presets). Out-of-4.x condition bytes (e.g., community Fill/Not-Fill) emit `DiagnosticCode::UnsupportedConditionByte` and skip the note rather than silently mutating it to `Always`.
  - Known community fields/tags (`sessionLayout`, `gridLayout`, `stutterRate`, `chordKeyboard`, `noteDataWithSplitProb`, `noteDataWithIteranceAndFill`, `dx7`, `c*` firmware versions) emit explicit `ImportDiagnostic` entries without silently mutating official 4.x song meaning.
  - `importOfficialSynthPresetXml` and `importOfficialKitPresetXml` (`CORE-002`): import `<sound>` and `<kit>` presets into patch summaries with **no note patterns**. Unexpected embedded `<noteRows>`/`<sessionClips>` emit `DiagnosticCode::IgnoredPresetNoteData` and are excluded.
- `tests/fixtures/official_4x/`:
  - `song_official_414.xml`, `synth_preset_414.xml`, `kit_preset_414.xml`, `song_community_130_diagnostics.xml`, and `README.md` provenance ledger (explicitly labeled as schema-derived synthetic fixtures cross-checked against `src/deluge/model/note/note_row.cpp` and `src/deluge/model/song/song.cpp`).
- `tests/core/persistence_test.cpp` & `tests/core/persistence_play.cpp` (`CorePersistencePlay`):
  - End-to-end verification: imports `song_official_414.xml` and executes it directly through `RtProjectScheduler`, verifying independent Kit row 2 (`length=18`, `2-of-2` iteration) fires at tick 18.

## ADR A023: Clip-versus-track patch parameter ownership

- **Context**: Official 4.x Deluge XML stores base instrument synthesis parameters under `<instruments>/<sound>` (or `<kit>/<soundSources>`), while individual `<instrumentClip>` elements may carry clip-level `<params>` / `<modKnobs>` overrides and automation.
- **Decision**: `Track` owns the canonical base patch definition (`ImportedPatchSummary` / future `PatchDefinition`). Clip-level parameter overrides are represented as an explicit clip-level override layer (never silently mutating the Track's base patch during import), and import emits `DiagnosticCode::ClipPatchOverridePresent` with `hasClipOverride = true` when present.
- **Consequences**: Song import preserves Track base patch integrity across multiple clips on the same Track, and T026 (`src/audio` + legacy DSP adapter) can apply base Track patch + optional clip override deterministically.

## Verification record

- `deluge-rethink:local` (GCC 14.2.0, C++23, `-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Werror`):
  - 64-bit Debug: **14/14 CTest entries passed** (exit 0)
  - 32-bit Debug (`-m32`): **14/14 CTest entries passed** (exit 0)
  - 64-bit ASan + UBSan + LSan (`detect_leaks=1`): **14/14 CTest entries passed** (exit 0)
- `deluge-rethink-arm:local` (`arm-linux-gnueabihf-g++-14` 14.2.0 + `qemu-arm` 8.2.2):
  - Release `-O3` & MinSizeRel `-Os` ARMv7-A Cortex-A9/NEON cross-compile: **PASS** (exit 0)
  - `qemu-arm` execution: **14/14 CTest entries passed** (exit 0), including `CorePersistencePlay`.
- **Hardware-unverified**: host and QEMU results do not cover SD-card FatFs I/O or hardware timing.
