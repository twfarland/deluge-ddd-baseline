# Official 4.x XML Fixture Corpus (T025)

## Provenance

These fixtures are **schema-derived synthetic fixtures** authored specifically for deterministic host/ARM verification of `src/adapters/persistence/official_xml_importer.{hpp,cpp}`. They do **not** claim to be third-party factory recordings or user-exported SD card songs.

Every XML tag, attribute name, and 22-hex-character `noteDataWithLift` record format (`pos:8 hex`, `length:8 hex`, `velocity:2 hex`, `lift:2 hex`, `probability:2 hex`) is cross-checked directly against the repository's legacy serializer/deserializer:
- `src/deluge/model/note/note_row.cpp` (lines 3524–3665: `noteDataWithLift`, `noteDataWithSplitProb`, `noteDataWithIteranceAndFill`, independent `length`)
- `src/deluge/model/song/song.cpp` (lines 1620–1670: `firmwareVersion`, `earliestCompatibleFirmware`, `sessionLayout`)
- `docs/rethink/behavior.md` (`CORE-002`, `CORE-014`, `CORE-026`) and `docs/rethink/sequencing-research.md` (`P009` bytes 21–55).

## Fixture inventory

- `song_official_414.xml`: Official `4.1.4` song with 1 Synth track (2 clips across Sections 0 and 1, exercising `Always`, `SustainedLoop`, `FreshPercent`, `LatchedPercent`, and a clip-level `<params>` override), 1 Kit track (2 `noteRow`s with independent lengths `24` and `18` and `2-of-2` iteration byte `0x16`), and `<sections>`.
- `synth_preset_414.xml`: Official `4.1.4` `<sound>` preset with oscillator and envelope parameters and no note patterns (`CORE-002`).
- `kit_preset_414.xml`: Official `4.1.4` `<kit>` preset with 2 `<sound>` drum rows and no note patterns (`CORE-002`).
- `song_community_130_diagnostics.xml`: Synthetic community `c1.3.0` song containing unsupported community fields (`sessionLayout`, `gridLayout`, `noteDataWithSplitProb`, and an out-of-4.x condition byte `0x40`) to verify explicit diagnostics without silent semantic mutation (`CORE-014`, `CORE-026`).
