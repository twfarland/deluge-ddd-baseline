#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Unit tests for scripts/rethink/sd_backup.py (T044)."""

import tempfile
import unittest
from pathlib import Path

import sd_backup


class TestSdBackup(unittest.TestCase):
    def _populate_sd(self, sd: Path) -> None:
        (sd / "SONGS").mkdir(parents=True)
        (sd / "SYNTHS").mkdir(parents=True)
        (sd / "SAMPLES").mkdir(parents=True)
        (sd / "SONGS" / "SONG001.XML").write_text("<song>orig</song>", encoding="utf-8")
        (sd / "SYNTHS" / "BASS.XML").write_text("<sound>bass</sound>", encoding="utf-8")
        (sd / "SAMPLES" / "KICK.WAV").write_bytes(b"RIFF\x00\x01\x02\x03")

    def test_backup_verify_sandbox_stage_and_restore(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            sd = root / "sd"
            bak = root / "backup"
            self._populate_sd(sd)

            # 1. Backup with SHA-256 verification
            manifest = sd_backup.backup_sd(sd, bak)
            self.assertEqual(manifest["file_count"], 3)
            self.assertTrue((bak / sd_backup.MANIFEST_NAME).is_file())

            # Refuses overwrite without force
            with self.assertRaises(ValueError):
                sd_backup.backup_sd(sd, bak, force=False)

            # 2. Verify clean SD passes
            v1 = sd_backup.verify_sd_against_backup(sd, bak)
            self.assertTrue(v1["ok"])

            # 3. Writing strictly inside /DELUGE_DDD/ keeps verify green!
            exp_bin = root / "deluge-ddd.bin"
            orig_bin = root / "deluge-official-4.1.4.bin"
            exp_bin.write_bytes(b"EXP_BIN_DATA")
            orig_bin.write_bytes(b"ORIG_BIN_DATA")
            receipt = sd_backup.stage_firmware(sd, exp_bin, orig_bin, bak)
            self.assertTrue(receipt["experimental_path"].startswith("DELUGE_DDD/STAGING/"))
            self.assertTrue(receipt["rollback_path"].startswith("DELUGE_DDD/ROLLBACK/"))

            (sd / "DELUGE_DDD" / "SONGS" / "NEW.XML").write_text("<song>sandbox</song>", encoding="utf-8")
            v2 = sd_backup.verify_sd_against_backup(sd, bak)
            self.assertTrue(v2["ok"])
            self.assertIn("DELUGE_DDD/SONGS/NEW.XML", v2["sandbox_files"])

            # 4. Modifying a user file outside /DELUGE_DDD/ is caught immediately!
            (sd / "SONGS" / "SONG001.XML").write_text("<song>TAMPERED</song>", encoding="utf-8")
            v3 = sd_backup.verify_sd_against_backup(sd, bak)
            self.assertFalse(v3["ok"])
            self.assertEqual(v3["modified_user_files"], ["SONGS/SONG001.XML"])

            # 5. Restore repairs the user file and optionally removes /DELUGE_DDD/
            res = sd_backup.restore_sd(sd, bak, remove_sandbox=True)
            self.assertEqual(res["restored_files"], 3)
            self.assertFalse((sd / "DELUGE_DDD").exists())
            v4 = sd_backup.verify_sd_against_backup(sd, bak)
            self.assertTrue(v4["ok"])
            self.assertEqual((sd / "SONGS" / "SONG001.XML").read_text(encoding="utf-8"), "<song>orig</song>")


if __name__ == "__main__":
    unittest.main()
