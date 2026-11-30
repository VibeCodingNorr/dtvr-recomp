# SPDX-License-Identifier: GPL-3.0-only
"""Adding playback gains to existing sound sets in place (tools/soundtrack_apply.py)."""

import hashlib
import json
from pathlib import Path
import shutil
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from cd_soundtrack import build_cd_hybrid
import soundtrack_levels
from soundtrack import render_pack
from soundtrack_apply import apply_pack, load_pack, pack_roots, write_atomic
from test_cd_soundtrack import music_dir
from test_soundtrack import fake_levels, fake_run, inputs

LEVEL_KEYS = ("gain_db", "loudness_lufs", "true_peak_dbtp")


def strip_levels(root):
    """The catalog as the tools wrote it before the levels round."""
    path = root / "pack.json"
    catalog = json.loads(path.read_text())
    catalog.pop("levels", None)
    for entry in catalog["cues"].values():
        for key in LEVEL_KEYS:
            entry.pop(key, None)
    path.write_text(json.dumps(catalog, indent=2))
    return catalog


def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


class ApplyTests(unittest.TestCase):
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
        # An installation layout: INSTALL/data/music/packs/<id>, INSTALL/manifest.json.
        self.packs = self.root / "install/data/music/packs"
        midi, bank = inputs(self.root)
        render_pack(midi, [bank], self.packs / "rendered-gm")
        build_cd_hybrid(music_dir(self.root), self.packs / "rendered-gm", self.packs / "cd-hybrid")
        self.oggs = {p: sha(p) for p in self.packs.rglob("*.ogg")}
        for pack in ("rendered-gm", "cd-hybrid"):
            strip_levels(self.packs / pack)
        self.manifest = self.root / "install/manifest.json"
        self.manifest.write_text(json.dumps({"files": {
            "data/music/packs/rendered-gm/pack.json": sha(self.packs / "rendered-gm/pack.json"),
            "play": "0" * 64}}))

    def test_apply_directory_rendering_first(self):
        roots = pack_roots(self.packs)
        self.assertEqual([r.name for r in roots], ["rendered-gm", "cd-hybrid"])
        for root in roots:
            apply_pack(root)
        render = json.loads((self.packs / "rendered-gm/pack.json").read_text())
        hybrid = json.loads((self.packs / "cd-hybrid/pack.json").read_text())
        self.assertEqual(render["levels"]["render_gain_db"], 9.0)
        self.assertTrue(all(e["gain_db"] == 9.0 for e in render["cues"].values()))
        self.assertEqual(hybrid["cues"]["g0"]["gain_db"], -6.0)  # -29 + 9 - (-14)
        self.assertEqual(hybrid["cues"]["g2"]["gain_db"], 9.0)
        self.assertEqual(hybrid["levels"]["matched_to"], "rendered-gm")
        # Only pack.json changed; the manifest follows the rendering's pack.json.
        self.assertEqual({p: sha(p) for p in self.packs.rglob("*.ogg")}, self.oggs)
        files = json.loads(self.manifest.read_text())["files"]
        self.assertEqual(files["data/music/packs/rendered-gm/pack.json"], sha(self.packs / "rendered-gm/pack.json"))
        self.assertEqual(files["play"], "0" * 64)
        # Idempotent.
        before = (self.packs / "cd-hybrid/pack.json").read_text()
        apply_pack(self.packs / "cd-hybrid")
        self.assertEqual((self.packs / "cd-hybrid/pack.json").read_text(), before)

    def test_hybrid_without_its_rendering(self):
        shutil.rmtree(self.packs / "rendered-gm")
        catalog = apply_pack(self.packs / "cd-hybrid")
        self.assertIsNone(catalog["levels"]["matched_to"])
        self.assertEqual(catalog["cues"]["g2"]["gain_db"], 9.0)   # from its rendered g2 (-29 LUFS)
        self.assertEqual(catalog["cues"]["g0"]["gain_db"], -6.0)  # the recording at -20 LUFS

    def test_refusals_leave_the_set_unchanged(self):
        target = self.packs / "rendered-gm"
        (target / "cues/g3.ogg").write_bytes(b"changed")
        before = (target / "pack.json").read_text()
        with self.assertRaises(ValueError):
            apply_pack(target)
        self.assertEqual((target / "pack.json").read_text(), before)
        bad = json.loads(before)
        bad["cues"]["g1"]["gain_db"] = 99.0
        (target / "pack.json").write_text(json.dumps(bad))
        with self.assertRaises(ValueError):
            load_pack(target)
        self.assertFalse(list(target.glob(".pack-*")))  # no temporary file left

    def test_manifest_guard(self):
        render = self.packs / "rendered-gm"
        # A pack.json changed by hand (Ogg files intact) is not blessed into the manifest.
        edited = json.loads((render / "pack.json").read_text())
        edited["name"] = "Edited by hand"
        (render / "pack.json").write_text(json.dumps(edited))
        before_pack, before_manifest = (render / "pack.json").read_text(), self.manifest.read_text()
        with self.assertRaises(ValueError):
            apply_pack(render)
        self.assertEqual((render / "pack.json").read_text(), before_pack)
        self.assertEqual(self.manifest.read_text(), before_manifest)
        self.assertEqual(soundtrack_levels.main(["--apply", str(render)]), 1)

    def test_interrupted_run_recovers(self):
        render = self.packs / "rendered-gm"
        original = (render / "pack.json").read_text()
        apply_pack(render)
        written = (render / "pack.json").read_text()
        # Stopped after the manifest, before pack.json: the manifest holds the new hash.
        (render / "pack.json").write_text(original)
        self.assertEqual(json.loads(self.manifest.read_text())["files"]["data/music/packs/rendered-gm/pack.json"],
                         hashlib.sha256(written.encode()).hexdigest())
        apply_pack(render)
        self.assertEqual((render / "pack.json").read_text(), written)
        # A completed run again: the manifest vouches for the current file.
        apply_pack(render)
        self.assertEqual((render / "pack.json").read_text(), written)
        self.assertEqual(json.loads(self.manifest.read_text())["files"]["data/music/packs/rendered-gm/pack.json"],
                         sha(render / "pack.json"))

    def test_command_line(self):
        self.assertEqual(soundtrack_levels.main(["--apply", str(self.packs)]), 0)
        self.assertIn("gain_db", json.loads((self.packs / "cd-hybrid/pack.json").read_text())["cues"]["g0"])
        self.assertEqual(soundtrack_levels.main(["--apply", str(self.root / "nothing")]), 1)


class WriteAtomicTests(unittest.TestCase):
    """write_atomic syncs the file and its directory; a failed sync keeps the old file."""

    def setUp(self):
        self.directory = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.directory)
        self.path = self.directory / "pack.json"
        self.path.write_text("old")

    def test_syncs_file_and_directory(self):
        calls = []
        write_atomic(self.path, "new", fsync=calls.append)
        self.assertEqual(self.path.read_text(), "new")
        self.assertEqual(len(calls), 2)  # the temporary file, then the directory

    def test_failed_file_sync_keeps_old_file(self):
        def failing(_descriptor):
            raise OSError(5, "injected")
        with self.assertRaises(OSError):
            write_atomic(self.path, "new", fsync=failing)
        self.assertEqual(self.path.read_text(), "old")
        self.assertEqual(sorted(p.name for p in self.directory.iterdir()), ["pack.json"])


if __name__ == "__main__":
    unittest.main()
