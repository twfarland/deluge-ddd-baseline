# Legacy `src/deluge/` Deletion & Supersession Map (T045)

This map tracks every major legacy subsystem in `src/deluge/` (~202,534 LOC across 1,050 files) against its clean DDD replacement in Layers 1–4 and specifies the exact **Layer 5 physical-QA gate** required before deleting legacy code. **No legacy files are deleted prematurely prior to Layer 5 physical Deluge sign-off (`T049` → `T050`).**

| Legacy Subsystem (`src/deluge/`) | DDD Replacement Target | Replacement Status | Layer 5 Deletion Gate |
|---|---|---|---|
| `model/note/`, `model/clip/instrument_clip.*`, `model/model_stack.*` | `src/core/{composition,editing,performance,handoff,multiply,recording,rt_step}.*` | Complete (Layer 1, 100%) | Pass Manual QA Script `02` (`T049`) |
| `model/song/`, `playback/playback_handler.*`, `model/clip/clip_instance_vector.*` | `src/core/{project,arranger,sample_clock,parameter_scope}.*` | Complete (Layer 1, 100%) | Pass Manual QA Script `02` + `04` (`T049`) |
| `storage/storage_manager.*`, `storage/file_item.*` (XML serialization logic) | `src/core/{codec,project_codec}.*` + `src/adapters/persistence/official_xml_{importer,exporter}.*` | Complete (Layers 1–2, 100%) | Pass Manual QA Script `04` + SD sandbox verification (`T049`) |
| `io/midi/`, `io/cv/` (protocol encoding/decoding) | `src/adapters/io/{midi_cv_adapters,midi_input_adapter}.*` | Complete (Layer 2, 100%) | Pass Manual QA Script `04` (`T049`) |
| `gui/views/{instrument_clip_view,session_view,arranger_view}.*`, `gui/ui/` | `src/adapters/ui/{semantic_ui,semantic_ui_flows}.*` | Complete semantic model (Layer 2, 100%) | Wire physical PIC/OLED/7-seg (`T048`) + Pass Script `01` & `02` (`T049`) |
| `processing/sound/`, `dsp/`, `modulation/` (Subtractive, 2-op FM, Wavetable, FX, Mixer) | `src/audio/{patch,subtractive_engine,fm_wavetable_engine,fx_mixer,sample_looper_engine}.*` | Complete portable stereo RT engines (Layer 3, 100%) | Pass Manual QA Script `03` + 2.90 ms RZ/A1L WCET bench (`T049`) |
| `storage/audio/`, `storage/cluster/` (sample cache policy) | `src/core/media_boundary.hpp` + `src/adapters/media/cluster_sample_cache.*` | Complete LRU cache & capture sink (Layer 3, 100%) | Attach FatFs block reader (`T048`) + Pass Script `03` (`T049`) |
| `deluge.cpp`, `processing/engines/audio_engine.cpp` (top-level loop & ISR dispatch) | `src/adapters/platform/{platform_shell,sd_safety,rza1_entry}.*` | Complete shell, SPSC handoff & SD sandbox (Layer 4) | Attach RZ/A1L DMA/ISR vectors (`T048`) + Pass Scripts `00`–`04` (`T049`) |
| `RZA1/`, `drivers/`, `OSLikeStuff/`, `FatFs/` (low-level MCU peripheral drivers) | **RETAINED** (wrapped behind Layer 4 platform contracts) | Retained as Layer 5 hardware peripheral drivers | Not deleted; isolated behind narrow platform adapters |
| Community-only features (`gui/views/session_grid*`, `dsp/dx/*`, `performance_view*`, `horizontal_menus*`) | **DROPPED / DEFERRED** per [scope.md](scope.md) | Excluded by design | Delete cleanly in `T050` |
