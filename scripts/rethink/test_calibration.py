# SPDX-License-Identifier: GPL-3.0-or-later
"""Unit tests for the Official 4.1.4 Calibration Suite generator and WAV comparator."""

from __future__ import annotations

import json
import math
import tempfile
import unittest
from pathlib import Path

from audit_song_xml import audit_paths
from compare_calibration import (
    StereoAudio,
    envelope_correlation,
    find_sync_onset,
    measure_window,
    run_reference_diff,
)
from generate_calibration_suite import (
    encode_autoparam,
    encode_notes_hex,
    generate_suite,
    write_wav_mono16,
)


class CalibrationSuiteTests(unittest.TestCase):
    def test_autoparam_and_note_hex_encoding(self) -> None:
        ap = encode_autoparam(0x10000000, [(48, -536870912, False), (96, 2147483647, True)])
        self.assertEqual(ap, "0x10000000E0000000000000307FFFFFFF80000060")
        nh = encode_notes_hex([(0, 48, 64)])
        self.assertEqual(nh, "0x0000000000000030404014")

    def test_generated_suite_is_100_percent_official_4x_xml(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest = generate_suite(root)
            self.assertEqual(len(manifest["songs"]), 6)
            xml_files = sorted((root / "SONGS" / "CALIB").glob("*.XML"))
            self.assertEqual(len(xml_files), 6)
            report = audit_paths(xml_files)
            self.assertEqual(report.parse_errors, [])
            self.assertEqual(len(report.community_excluded), 0)
            self.assertEqual(report.official_gap_total, 0)
            self.assertEqual(report.coverage_percent, 100.0)
            self.assertTrue((root / "SAMPLES" / "CALIB" / "CAL_TONE.WAV").exists())
            self.assertTrue((root / "manifest.json").exists())

    def test_sync_alignment_and_window_metrics(self) -> None:
        sr = 44100
        # 0.1 s silence + 0.1 s 1 kHz pip + 0.4 s 440 Hz tone
        left = [0.0] * 4410 + [0.5 * math.sin(2.0 * math.pi * 1000.0 * i / sr) for i in range(4410)]
        left += [0.25 * math.sin(2.0 * math.pi * 440.0 * i / sr) for i in range(17640)]
        right = list(left)
        audio = StereoAudio(sr, left, right)
        onset = find_sync_onset(audio)
        self.assertAlmostEqual(onset, 4410, delta=5)
        m = measure_window(audio, onset, 0.15, 0.45, "tone")
        self.assertGreater(m.rms_db, -16.0)
        self.assertLess(m.rms_db, -14.0)
        self.assertEqual(envelope_correlation(audio, onset, audio, onset, 0.15, 0.45), 1.0)

    def test_reference_diff_identical_wavs_pass(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest = {"songs": [{"name": "CAL_TEST", "windows": [{"name": "w1", "start_s": 0.1, "end_s": 0.3}]}]}
            sr = 44100
            samples = [0.5 * math.sin(2.0 * math.pi * 440.0 * i / sr) for i in range(sr // 2)]
            write_wav_mono16(root / "ref" / "CAL_TEST.wav", samples)
            write_wav_mono16(root / "our" / "CAL_TEST.wav", samples)
            md = run_reference_diff(root / "ref", root / "our", manifest)
            self.assertIn("| `w1` | +0.00 |", md)
            self.assertIn("| PASS |", md)


if __name__ == "__main__":
    unittest.main()
