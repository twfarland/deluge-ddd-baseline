# Manual QA 04 — MIDI/MPE, 24-PPQN Sync, 1V/Oct CV/Gate, and Official XML Persistence

> **Target layer:** Layer 5 (`T049`).
> **Behavioral references:** `CORE-002`, `CORE-018`, `CORE-020`..`CORE-022`, `CORE-027`, `CORE-030`, `CORE-044`.

## 1. Objectives
1. Verify DIN MIDI and USB-MIDI In/Out, MIDI Learn, MPE per-note pitchbend/timbre/pressure, and 24-PPQN MIDI Clock Master/Follower sync.
2. Verify CV1/CV2 (1V/Oct pitch accuracy) and Gate1–Gate4 triggers with an external Eurorack/voltmeter/oscilloscope.
3. Verify **read-only loading of existing official 4.x `/SONGS/*.XML`**, **copy-on-write saving into `/DELUGE_DDD/SONGS/*.XML`**, and factory preset integrity (`CORE-002`).

## 2. Test Checklist

| ID | Interface / Scenario | Pass Criteria | Result |
| --- | --- | --- | --- |
| **MIDI-01** | **DIN + USB MIDI Out:** Play a MIDI Track (Ch 1) into an external synth or PC MIDI monitor | Accurate Note On/Off, Velocity, CC, Pitchbend; zero stuck notes on Stop or Track Mute | `NOT-RUN` |
| **MIDI-02** | **MIDI In + Learn + Recording:** Play external keyboard into Deluge; MIDI-learn cutoff knob; live-record 2-bar melody | Notes quantize/record cleanly; CC modulates cutoff smoothly; Overdub & Undo behave identically to pad entry | `NOT-RUN` |
| **MIDI-03** | **MPE Input:** Connect MPE controller (or send MPE test sequence on Ch 2–5) | Independent per-voice pitch bend, Y-axis (CC74), and channel pressure modulate separate voices cleanly | `NOT-RUN` |
| **MIDI-04** | **24-PPQN Clock Sync (Master & Follower):** Sync Deluge as Master to external drum machine, then as Follower to external DAW clock | Tight lock across 90–150 BPM; Start/Stop/Continue respected; no drift over 5 minutes | `NOT-RUN` |
| **CV-01** | **CV 1V/Oct Calibration:** Output `C2`, `C3`, `C4`, `C5` on CV1 & CV2; measure with voltmeter or calibrated VCO | `1.000 V +/- 5 mV` per octave across 4 octaves | `NOT-RUN` |
| **CV-02** | **Gate 1–4 & Analog Clock Out:** Trigger 16th-note pattern on Gate 1–4 | Crisp rising/falling edges (5V/12V per setting), zero missed triggers, clean gate-off on Stop | `NOT-RUN` |
| **XML-01** | **Official 4.x Song Read-Only Load:** Load 3 existing songs from your real `/SONGS/` directory | Songs load with intact tracks, notes, sections, BPM, and sound patches; playback matches original arrangement | `NOT-RUN` |
| **XML-02** | **Sandboxed Copy-on-Write Save:** Edit one loaded song and press `SAVE` | UI confirms save inside `/DELUGE_DDD/SONGS/...`; reloading from `/DELUGE_DDD/SONGS/...` preserves all edits | `NOT-RUN` |
| **XML-03** | **SD Integrity Verification (`CORE-044`):** Eject SD card and run `python scripts/rethink/sd_backup.py verify --sd <SD> --backup <BACKUP>` | Exit code `0`: **zero** files modified or deleted under `/SONGS`, `/SYNTHS`, `/KITS`, `/SAMPLES` | `NOT-RUN` |
| **XML-04** | **Cross-Firmware Round-Trip:** Copy a saved `/DELUGE_DDD/SONGS/TEST.XML` to a test slot and boot Official 4.1.4 | Official 4.1.4 loads the DDD-exported XML cleanly with matching notes, BPM, and tracks (`CORE-002`) | `NOT-RUN` |

## 3. Layer 5 Gate Sign-Off
All items in `00` through `04` must record `PASS` on physical hardware (OLED 4.1 and/or Classic 7-segment 4.0) before authorizing `T050` (legacy `src/deluge/` deletion).
