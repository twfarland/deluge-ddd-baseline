# Manual QA 01 — Boot, Display (OLED 4.1 & Classic 7-Segment 4.0), and Pad Grid

> **Target layer:** Layer 5 (`T048` / `T049`). Run **after** completing [00-sd-backup-and-rollback.md](00-sd-backup-and-rollback.md).
> **Behavioral references:** `CORE-019`, `CORE-028`, `CORE-042`, `CORE-044`, `CORE-048`.

## 1. Objectives
1. Confirm clean cold boot, watchdog stability, and SDRAM/SRAM initialization on RZ/A1L hardware.
2. Verify both **OLED 4.1 (128x48 SSD1309)** and **Classic 7-segment Numeric 4.0 (4-char + decimal points)** display paths via the semantic `DisplaySurface` adapter.
3. Verify PIC pad matrix scanning, RGB pad rendering, encoder quadrature detents, and zero stuck keys.
4. Confirm SD card mount is read-only for original user folders and sandboxed to `/DELUGE_DDD/` for writes.

## 2. Pre-Test Setup
- Verified SD backup exists on PC (`00-sd-backup-and-rollback.md`).
- Headphones or line-out connected at low monitoring volume (protect speakers against any bring-up DC pop).
- Power supply or charged internal battery (> 50%).

## 3. Test Matrix

| ID | Action | Expected Result (OLED 4.1) | Expected Result (Classic 7-Seg 4.0) | Result |
| --- | --- | --- | --- | --- |
| **BOOT-01** | Power on with staged firmware | Clean boot in `< 2.5s`, no audio pop/click, initial Song/Clip view shown | Clean boot in `< 2.5s`, no audio pop, 4-char BPM/Clip code shown (e.g. `120` / `SYN1`) | `NOT-RUN` |
| **BOOT-02** | Power on with **no SD card** inserted | Graceful boot with `NO CARD` notice, no crash or infinite hang | Graceful boot with `CARD` blink, no crash | `NOT-RUN` |
| **BOOT-03** | Hot-insert SD card after boot | Card mounts cleanly; `/SONGS` readable; no audio dropout | Card mounts cleanly; `/SONGS` readable; no audio dropout | `NOT-RUN` |
| **DISP-01** | Turn `TEMPO` encoder +/- 10 detents | Smooth BPM readout update (`120.0` -> `130.0`), zero tearing or flicker | 4-digit BPM updates cleanly on every detent, decimal point accurate | `NOT-RUN` |
| **DISP-02** | Open `LOAD` browser and scroll 20 songs | Song names scroll smoothly with highlighted selection bar | 4-char official-style scrolling/abbreviation (`SONG001` -> `001` / scroll) | `NOT-RUN` |
| **DISP-03** | Trigger popup notice (`SAVE`, `CANT`, `UNDO`) | Clear transient popup that auto-dismisses without corrupting main canvas | Clear 4-char transient code (`DONE`, `CANT`, `UNDO`) returning cleanly to prior readout | `NOT-RUN` |
| **GRID-01** | Press every corner pad `(0,0)`, `(15,0)`, `(0,7)`, `(15,7)` + sidebar mute/audition columns | Exact pad lights within `< 10 ms`; zero ghosting on adjacent rows/columns | Identical | `NOT-RUN` |
| **GRID-02** | Press `PLAY` / `STOP` 20 times rapidly | Playhead column sweeps smoothly across 16 columns at exact BPM; zero stuck LEDs | Identical | `NOT-RUN` |
| **GRID-03** | Turn `SELECT`, `X-SCROLL`, `Y-SCROLL`, and gold parameter encoders (`Lower`/`Upper`) | Crisp 1:1 detent tracking; no reverse jumps or missed steps | Identical | `NOT-RUN` |
| **SAFE-01** | Power off, pull SD card, run `sd_backup.py verify` on PC | `0 modified`, `0 missing` in `/SONGS`, `/SYNTHS`, `/KITS`, `/SAMPLES` | Identical | `NOT-RUN` |

## 4. Failure Escalation
- If any `BOOT-*` fails: power off immediately, restore official `.bin` via `SHIFT` + Power (see `00-sd-backup-and-rollback.md`), and log serial/SWD trace if available.
- If `SAFE-01` ever reports a modified user file: **STOP immediately** (Blocker), restore from backup, and file a defect against `SdPathPolicy` / filesystem adapter before any further hardware run.
