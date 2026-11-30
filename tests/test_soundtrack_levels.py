# SPDX-License-Identifier: GPL-3.0-only
"""Playback gains of sound sets: EBU R128 parsing, the rendering's one gain, recordings
matched to the rendering, the peak ceiling, and the catalog fields."""

import json
import shutil
import subprocess
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import soundtrack_levels as levels
from soundtrack import BACKGROUND, CUES, render_pack, validate_catalog
from cd_soundtrack import RECORDINGS, build_cd_hybrid
from test_cd_soundtrack import music_dir
from test_soundtrack import fake_levels, fake_run, inputs

SUMMARY = """[Parsed_ebur128_0 @ 0x1] Summary:

  Integrated loudness:
    I:         -22.2 LUFS
    Threshold: -32.5 LUFS

  Loudness range:
    LRA:         3.8 LU

  True peak:
    Peak:       -8.3 dBFS
"""


class LevelTests(unittest.TestCase):
    def test_parse_summary(self):
        self.assertEqual(levels.parse_ebur128("noise\n" + SUMMARY),
                         {"loudness_lufs": -22.2, "true_peak_dbtp": -8.3})
        silent = SUMMARY.replace("-22.2", "-70.0").replace("-8.3", "-inf")
        self.assertEqual(levels.parse_ebur128(silent), {"loudness_lufs": -70.0, "true_peak_dbtp": -120.0})
        with self.assertRaises(ValueError):
            levels.parse_ebur128("no summary")

    def test_render_gain_reference_and_ceiling(self):
        quiet = {cue: {"loudness_lufs": -29.0, "true_peak_dbtp": -12.0} for cue in CUES}
        self.assertEqual(levels.render_gain(quiet), 9.0)  # -20 LUFS reference
        quiet["e2"] = {"loudness_lufs": -19.5, "true_peak_dbtp": -3.9}
        self.assertEqual(levels.render_gain(quiet), 9.0)  # a loud event cue does not hold the set back
        self.assertEqual(levels.cue_gain(quiet["e2"], 9.0), 2.9)  # but is itself kept at -1 dBTP
        self.assertEqual(levels.cue_gain(quiet["g0"], 9.0), 9.0)
        mixed = {cue: {"loudness_lufs": -30.0, "true_peak_dbtp": -20.0} for cue in CUES}
        mixed["g0"]["loudness_lufs"] = -20.0  # energy mean, not the mean of the numbers
        self.assertAlmostEqual(levels.render_gain(mixed), round(-20.0 - levels.energy_mean(
            [-20.0, -30.0, -30.0, -30.0, -30.0, -30.0]), 2))
        silent = {cue: {"loudness_lufs": -70.0, "true_peak_dbtp": -120.0} for cue in CUES}
        self.assertEqual(levels.render_gain(silent), 0.0)

    def test_recording_gain(self):
        # g0 of the real sets: the recording -14.2 LUFS, the rendering -26.8 LUFS at +7.3 dB.
        self.assertEqual(levels.recording_gain({"loudness_lufs": -14.2, "true_peak_dbtp": 0.0}, -26.8, 7.3), -5.3)
        # A quiet recording is not lifted above the ceiling.
        self.assertEqual(levels.recording_gain({"loudness_lufs": -40.0, "true_peak_dbtp": -3.0}, -26.8, 7.3), 2.0)
        self.assertEqual(levels.clamp_gain(-80.0, -100.0), levels.GAIN_LIMITS[0])

    def test_catalog_fields(self):
        levels.validate_cue_level({})  # sets built before this round
        levels.validate_cue_level({"gain_db": 3.0, "loudness_lufs": -23.0, "true_peak_dbtp": -4.0})
        for bad in ({"gain_db": 25.0, "loudness_lufs": -23.0, "true_peak_dbtp": -4.0},
                    {"gain_db": float("nan"), "loudness_lufs": -23.0, "true_peak_dbtp": -4.0},
                    {"gain_db": 1.0}):
            with self.assertRaises(ValueError):
                levels.validate_cue_level(bad)


@unittest.skipUnless(shutil.which("ffmpeg"), "FFmpeg is not installed")
class MeasurementTests(unittest.TestCase):
    def test_generated_tone(self):
        # A 997 Hz sine at -20 dBFS in both channels measures about -20 LUFS (BS.1770 is
        # calibrated so that a full-scale 997 Hz sine in one channel reads -3.01 LUFS).
        with tempfile.TemporaryDirectory() as temporary:
            tone = Path(temporary) / "tone.wav"
            subprocess.run(["ffmpeg", "-nostdin", "-v", "error", "-f", "lavfi", "-i",
                            "aevalsrc=0.1*sin(2*PI*997*t):s=44100:d=4", "-af",
                            "pan=stereo|c0=c0|c1=c0", str(tone)], check=True)
            measured = levels.measure_loudness(tone)
            self.assertAlmostEqual(measured["loudness_lufs"], -20.0, delta=1.0)
            self.assertAlmostEqual(measured["true_peak_dbtp"], -20.0, delta=0.6)


class PackLevelTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        for p in (patch("soundtrack.tool_versions", return_value={"test": "synthetic"}),
                  patch("soundtrack.run", side_effect=fake_run), patch("soundtrack.probe_ogg", return_value=2.5),
                  patch("cd_soundtrack.probe_ogg", return_value=178.25),
                  patch("soundtrack_levels.measure_loudness", side_effect=fake_levels)):
            p.start()
            self.addCleanup(p.stop)
        midi, bank = inputs(self.root)
        self.render = render_pack(midi, [bank], self.root / "rendered")

    def test_rendering_and_hybrid_gains(self):
        gain = self.render["levels"]["render_gain_db"]
        self.assertEqual(gain, 9.0)  # every synthetic rendering at -29 LUFS, peaks -10 dBTP
        self.assertEqual({e["gain_db"] for e in self.render["cues"].values()}, {gain})
        self.assertEqual(self.render["levels"]["reference_lufs"], -20.0)
        self.assertEqual(self.render["levels"]["background"], BACKGROUND)
        written = json.loads((self.root / "rendered/pack.json").read_text())
        validate_catalog(written)
        self.assertEqual(written["cues"]["g0"]["loudness_lufs"], -29.0)
        hybrid = build_cd_hybrid(music_dir(self.root), self.root / "rendered", self.root / "hybrid")
        for cue in RECORDINGS:
            entry = hybrid["cues"][cue]
            # -29 + 9 - (-14) = -6: the recording plays as loud as the rendering it replaces.
            self.assertEqual(entry["gain_db"], -6.0)
            self.assertEqual(entry["loudness_lufs"], -14.0)
        self.assertEqual(hybrid["cues"]["g2"]["gain_db"], gain)
        self.assertEqual(hybrid["levels"]["render_gain_db"], gain)

    def test_hybrid_from_a_rendering_without_levels(self):
        catalog = json.loads((self.root / "rendered/pack.json").read_text())
        for entry in catalog["cues"].values():
            for key in ("gain_db", "loudness_lufs", "true_peak_dbtp"):
                del entry[key]
        del catalog["levels"]
        (self.root / "rendered/pack.json").write_text(json.dumps(catalog))
        hybrid = build_cd_hybrid(music_dir(self.root), self.root / "rendered", self.root / "hybrid")
        self.assertEqual(hybrid["cues"]["g2"]["gain_db"], 9.0)
        self.assertEqual(hybrid["cues"]["g0"]["gain_db"], -6.0)
        # The rendering's own catalog stays as it was.
        self.assertNotIn("levels", json.loads((self.root / "rendered/pack.json").read_text()))


if __name__ == "__main__":
    unittest.main()
