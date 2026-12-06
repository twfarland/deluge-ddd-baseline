# Manual QA 00 — SD Card Backup, Safe Staging, Verification, and Rollback

> **Hardware prerequisite:** Applies to physical Synthstrom Deluge units (**OLED 4.1** and **Classic 7-segment Numeric 4.0**) during **Layer 5** bring-up (`T048`–`T050`).
> **Golden rule:** Never flash or boot experimental firmware on a Deluge SD card without first taking a verified SHA-256 backup and keeping all firmware writes strictly sandboxed inside `/DELUGE_DDD/`.

## 1. Objectives
1. Capture a complete, SHA-256-verified backup of your existing Deluge SD card (songs, synths, kits, samples, existing firmware `.bin`, and settings).
2. Stage a test firmware `.bin` safely without modifying `/SONGS`, `/SYNTHS`, `/KITS`, or `/SAMPLES`.
3. Verify after any test session that zero original user files were modified or deleted.
4. Confirm instant, lossless rollback to official 4.x firmware (or full SD restore).

## 2. Prerequisites
- PC with Python 3.10+ and SD card reader.
- Your current Deluge SD card (e.g. mounted at `E:\` on Windows, `/Volumes/DELUGE` on macOS, or `/media/$USER/DELUGE` on Linux).
- At least 2x the used SD card space free on your PC drive (e.g., `C:\deluge-backups\2026-baseline`).
- Copy of your known-good official 4.x firmware `.bin` (kept inside the backup AND optionally in `/DELUGE_DDD/ROLLBACK/`).

## 3. Procedure

### Step 3.1 — Full Verified SD Card Backup
Run from the repository root (substitute your actual SD mount path and backup folder):
```powershell
python scripts/rethink/sd_backup.py backup --sd E:\ --out C:\deluge-backups\baseline
```
**Expected output:**
- Completes with exit code `0`.
- Creates `C:\deluge-backups\baseline\files\...` and `C:\deluge-backups\baseline\manifest.json`.
- Prints total file count and total bytes backed up.

### Step 3.2 — Pre-Test Integrity Verification
Immediately verify the SD card against the freshly created manifest:
```powershell
python scripts/rethink/sd_backup.py verify --sd E:\ --backup C:\deluge-backups\baseline
```
**Pass criteria:**
- Exit code `0`, `0 modified`, `0 missing`, `0 unexpected` user files.

### Step 3.3 — Safe Test Staging (Non-Destructive)
Build (or use the freshly built) Shift-bootable RZ/A1L OLED firmware image:
```powershell
docker run --rm -v "$PWD:/workspace:rw" deluge-rethink-baremetal:local bash -c "sed 's/\r$//' /workspace/scripts/rethink/build_deluge_oled_bin.sh | bash -s /workspace /workspace/build-oled"
```
Then stage `build-oled\deluge-ddd-oled.bin` onto the SD card:
```powershell
python scripts/rethink/sd_backup.py stage --sd E:\ --firmware build-oled\deluge-ddd-oled.bin --backup C:\deluge-backups\baseline
```
What `stage` does:
1. Refuses to proceed unless `--backup` contains a valid `manifest.json` whose user folders match the SD card.
2. Creates `/DELUGE_DDD/` (and `/DELUGE_DDD/SONGS/`, `/DELUGE_DDD/SYNTHS/`, `/DELUGE_DDD/KITS/`, `/DELUGE_DDD/ROLLBACK/`) on the SD card.
3. Archives any existing root `*.bin` firmware file into `/DELUGE_DDD/ROLLBACK/` before placing the test `.bin` at the SD root (so Deluge Shift-boot sees exactly one `.bin` to flash).
4. Never writes to `/SONGS`, `/SYNTHS`, `/KITS`, or `/SAMPLES`.

### Step 3.4 — Post-Session Non-Destructive Audit
After testing on hardware, safely eject the SD card from Deluge, reinsert it into your PC, and run:
```powershell
python scripts/rethink/sd_backup.py verify --sd E:\ --backup C:\deluge-backups\baseline
```
**Pass criteria:**
- Every file under `/SONGS`, `/SYNTHS`, `/KITS`, and `/SAMPLES` matches its original SHA-256 hash (`0 modified`, `0 missing`).
- Any newly saved test files appear **only** under `/DELUGE_DDD/` (ignored by user-folder verification unless `--strict-root` is passed).

### Step 3.5 — Instant Firmware Rollback (On-Device) & Full SD Restore (PC)
1. **Return to Official 4.x Firmware on Deluge:**
   - Remove the test `.bin` from SD root and copy your original official 4.x `.bin` from `/DELUGE_DDD/ROLLBACK/` (or your PC backup) to the SD root.
   - Insert SD card into Deluge, **hold `SHIFT`**, and power on.
   - Wait for OLED `DONE` / 7-segment `DONE` confirmation (solid pad ring / bootloader completion), then power-cycle.
2. **Full SD Card Restore (if ever needed):**
   ```powershell
   python scripts/rethink/sd_backup.py restore --sd E:\ --backup C:\deluge-backups\baseline --confirm-restore
   ```
   - Re-verify with `sd_backup.py verify --sd E:\ --backup C:\deluge-backups\baseline` and confirm exit code `0`.

## 4. Sign-Off Record
| Check | Hardware Variant | Result (`PASS`/`FAIL`/`NOT-RUN`) | Date & Tester | Notes |
| --- | --- | --- | --- | --- |
| 3.1 Backup + manifest | PC | `NOT-RUN` | | |
| 3.2 Pre-test verify | PC | `NOT-RUN` | | |
| 3.3 Safe stage | PC | `NOT-RUN` | | |
| 3.4 Post-test verify (`/SONGS` untouched) | OLED / 7-seg | `NOT-RUN` | | |
| 3.5 Shift-boot rollback to Official 4.x | OLED / 7-seg | `NOT-RUN` | | |
