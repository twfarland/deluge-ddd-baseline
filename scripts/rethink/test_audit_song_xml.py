# SPDX-License-Identifier: GPL-3.0-or-later
"""Unit tests for scripts/rethink/audit_song_xml.py."""

from __future__ import annotations

import json
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import audit_song_xml  # noqa: E402


FULLY_SUPPORTED_SONG = """\
<song firmwareVersion="4.1.4" timePerTimerTick="919" timerTickFraction="0" insideWorldTickMagnitude="0">
  <instruments>
    <sound name="Lead" mode="subtractive">
      <osc1 type="saw" />
      <osc2 type="square" />
      <defaultParams env1Attack="0x80000000" lpfFrequency="0x20000000" volume="0x40000000" />
    </sound>
  </instruments>
  <sections>
    <section id="0" numRepeats="-1" />
  </sections>
  <sessionClips>
    <instrumentClip instrumentPresetName="Lead" length="8" section="0">
      <noteRows>
        <noteRow y="60" noteDataWithLift="0x0000000000000004644014" />
      </noteRows>
    </instrumentClip>
  </sessionClips>
</song>
"""

SONG_WITH_OFFICIAL_GAPS_AND_COMMUNITY = """\
<song firmwareVersion="4.1.4" timePerTimerTick="919" swingAmount="6" xScroll="0" sessionLayout="grid">
  <instruments>
    <sound name="Pad" polyphonic="auto" lpfMode="24dB" voicePriority="1">
      <osc1 type="sample" timeStretchEnable="1">
        <sampleRanges>
          <sampleRange rangeTopNote="60" fileName="SAMPLES/PIANO_C3.WAV" />
        </sampleRanges>
      </osc1>
      <arpeggiator mode="up" numOctaves="2" />
      <patchCables>
        <patchCable source="env2" destination="lpfFrequency" amount="0x20000000" />
      </patchCables>
      <dx7 />
      <defaultParams hpfFrequency="0x80000000" portamento="0x80000000" modulator1Amount="0x10000000" />
    </sound>
  </instruments>
  <arrangementOnlyTracks />
</song>
"""


class AuditSongXmlTest(unittest.TestCase):
    def test_fully_supported_song_reports_100_percent_and_strict_passes(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            p = Path(td) / "SONG001.XML"
            p.write_text(FULLY_SUPPORTED_SONG, encoding="utf-8")
            report = audit_song_xml.audit_paths([Path(td)])
            self.assertEqual(report.files_scanned, 1)
            self.assertEqual(report.parse_errors, [])
            self.assertEqual(report.official_gap_total, 0)
            self.assertEqual(report.community_excluded, {})
            self.assertEqual(report.unknown_elements, {})
            self.assertEqual(report.unknown_attributes, {})
            self.assertAlmostEqual(report.coverage_percent, 100.0)
            self.assertEqual(audit_song_xml.main([str(p), "--strict"]), 0)

    def test_detects_official_gaps_and_separates_community_tags(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            p = Path(td) / "SONG002.XML"
            p.write_text(SONG_WITH_OFFICIAL_GAPS_AND_COMMUNITY, encoding="utf-8")
            report = audit_song_xml.audit_paths([p])

            self.assertEqual(report.files_scanned, 1)
            self.assertGreater(report.official_gap_total, 0)
            # Newly supported Official 4.1 tags are now counted as supported!
            self.assertIn("arpeggiator", report.supported_elements)
            self.assertIn("patchCables", report.supported_elements)
            self.assertIn("song.swingAmount", report.supported_attributes)
            self.assertIn("sampleRange.rangeTopNote", report.supported_attributes)
            self.assertIn("defaultParams.hpfFrequency", report.supported_attributes)
            # Remaining gaps are still accurately flagged
            self.assertIn("arrangementOnlyTracks", report.official_gap_elements)
            self.assertIn("song.xScroll", report.official_gap_attributes)
            self.assertIn("sound.voicePriority", report.official_gap_attributes)
            self.assertIn("defaultParams.modulator1Amount", report.official_gap_attributes)

            # Community tags must be isolated from Official 4.x gaps
            self.assertIn("song.sessionLayout", report.community_excluded)
            self.assertIn("<dx7>", report.community_excluded)
            self.assertNotIn("dx7", report.official_gap_elements)

            # Strict mode returns non-zero when Official 4.x gaps exist
            self.assertEqual(audit_song_xml.main([str(p), "--strict"]), 1)

            # JSON output parses cleanly
            as_json = json.dumps(report.to_dict())
            parsed = json.loads(as_json)
            self.assertEqual(parsed["files_scanned"], 1)
            self.assertLess(parsed["official_coverage_percent"], 100.0)

    def test_handles_malformed_xml_gracefully(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            p = Path(td) / "BROKEN.XML"
            p.write_text("<song><unclosed>", encoding="utf-8")
            report = audit_song_xml.audit_paths([p])
            self.assertEqual(len(report.parse_errors), 1)
            self.assertEqual(audit_song_xml.main([str(p), "--strict"]), 1)


if __name__ == "__main__":
    unittest.main()
