# SPDX-License-Identifier: GPL-3.0-or-later
import tempfile
import unittest
from pathlib import Path

from deluge_sim import (
    is_inside_sandbox,
    list_sd_songs,
    safe_normalize_sd_path,
    save_copy_on_write,
    summarize_song_xml,
)


SAMPLE_XML = """<song firmwareVersion="4.1.4" timePerTimerTick="861">
  <instruments>
    <sound name="Lead"><osc1 type="saw" /></sound>
    <sound name="Bell" mode="fm"><osc1 type="fm" /></sound>
    <kit name="Drums" />
  </instruments>
  <sections><section id="0" numRepeats="-1" /></sections>
  <sessionClips>
    <instrumentClip instrumentPresetName="Lead" length="16" section="0">
      <noteRows>
        <noteRow y="60" noteDataWithLift="0x00000000000000046E40140000000800000004644014" />
      </noteRows>
    </instrumentClip>
  </sessionClips>
</song>
"""


class DelugeSimTests(unittest.TestCase):
    def test_sandbox_and_traversal_guards(self) -> None:
        self.assertEqual(safe_normalize_sd_path("songs\\TRACK.xml"), "/songs/TRACK.xml")
        self.assertTrue(is_inside_sandbox("/DELUGE_DDD/SONGS/A.XML"))
        self.assertTrue(is_inside_sandbox("/deluge_ddd/songs/a.xml"))
        self.assertFalse(is_inside_sandbox("/SONGS/A.XML"))
        self.assertFalse(is_inside_sandbox("/DELUGE_DDD_EVIL/A.XML"))
        with self.assertRaises(ValueError):
            safe_normalize_sd_path("/DELUGE_DDD/../SONGS/A.XML")

    def test_list_summarize_and_copy_on_write_save(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            songs_dir = root / "SONGS"
            songs_dir.mkdir(parents=True)
            orig = songs_dir / "MYTRACK.XML"
            orig.write_text(SAMPLE_XML, encoding="utf-8")

            songs = list_sd_songs(root)
            self.assertEqual(songs, ["/SONGS/MYTRACK.XML"])

            summary = summarize_song_xml(SAMPLE_XML, "/SONGS/MYTRACK.XML")
            self.assertEqual(summary["firmwareVersion"], "4.1.4")
            self.assertGreaterEqual(summary["bpm"], 125)
            self.assertLessEqual(summary["bpm"], 130)
            self.assertEqual(len(summary["tracks"]), 3)
            self.assertEqual(summary["tracks"][1]["engine"], "FM")
            self.assertEqual(summary["tracks"][2]["kind"], "Kit")
            self.assertEqual(summary["grid"][7][0], 1)
            self.assertEqual(summary["grid"][7][8], 1)

            saved_path = save_copy_on_write(root, "/SONGS/MYTRACK.XML", "<song>EDITED</song>")
            self.assertEqual(saved_path, "/DELUGE_DDD/SONGS/MYTRACK.XML")
            # Original user song MUST remain byte-for-byte untouched!
            self.assertEqual(orig.read_text(encoding="utf-8"), SAMPLE_XML)
            self.assertTrue((root / "DELUGE_DDD" / "SONGS" / "MYTRACK.XML").exists())


if __name__ == "__main__":
    unittest.main()
