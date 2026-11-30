# SPDX-License-Identifier: GPL-3.0-only
"""Add measured playback gains to sound sets that were built without them (in place).

`python3 tools/soundtrack_levels.py --apply PATH ...` (docs/soundtracks.md "Levels"):
PATH is one set (a directory with pack.json) or a directory of sets (data/music/packs).
Only pack.json changes (written to a temporary file and renamed); the Ogg files stay as
they are. A rendering (source kind soundfont-render) gets the gains of
tools/soundtrack_levels.py; a cd-hybrid or release-ogg-hybrid set takes them for its
rendered cues from the rendering it was composed from, found beside it under the
supplement's pack id with the same MIDI (or Ogg) hashes, and matches each recording to that
rendering's cue. Without that rendering the recordings are matched to the reference
level itself (REFERENCE_LUFS, the rendering's background average) and the set's rendered
cues get the gain computed from the rendered background cues it holds (g2). Running it
again measures again and writes the same values.

When the set belongs to an installation whose manifest.json hashes its pack.json (sets the
installer built), the entry is updated to the new hash, so that the installation still
verifies and can be updated (tools/installation_manifest.py, tools/installer_update.py) --
but only while the manifest vouches for the pack.json being replaced (write_pack).
"""

import copy
import errno
import hashlib
import json
import os
from pathlib import Path
import re
import tempfile

import soundtrack_levels as levels
from soundtrack import BACKGROUND, CUES, add_render_levels, digest

KINDS = ("soundfont-render", "cd-hybrid", "release-ogg-hybrid")
RECORDING_SOURCES = ("cd-recording", "release-ogg-recording")


def load_pack(root):
    """The validated catalog of a set: identity, all 25 cues as local files with their hashes."""
    root = Path(root)
    catalog_path = root / "pack.json"
    if root.is_symlink() or catalog_path.is_symlink() or not catalog_path.is_file():
        raise ValueError(f"No local pack.json in {root}")
    if catalog_path.stat().st_size > 1024 * 1024:
        raise ValueError("Oversized pack.json")
    catalog = json.loads(catalog_path.read_text())
    if (not isinstance(catalog, dict) or catalog.get("schema_version") != 1
            or catalog.get("source_kind") not in KINDS or catalog.get("asset_complete") is not True):
        raise ValueError(f"Unsupported sound set catalog: {root.name}")
    if catalog.get("id") != root.name or not re.fullmatch(r"[a-z0-9][a-z0-9-]{0,47}", root.name):
        raise ValueError(f"Sound set id does not match its directory: {root.name}")
    cues = catalog.get("cues")
    if not isinstance(cues, dict) or set(cues) != set(CUES) or catalog.get("background_order") != BACKGROUND:
        raise ValueError(f"Incomplete sound set: {root.name}")
    for cue, entry in cues.items():
        path = root / "cues" / f"{cue}.ogg"
        if (not isinstance(entry, dict) or entry.get("file") != f"cues/{cue}.ogg" or path.is_symlink()
                or not path.is_file()):
            raise ValueError(f"Missing or linked cue {cue} in {root.name}")
        if not isinstance(entry.get("ogg_sha256"), str) or digest(path) != entry["ogg_sha256"]:
            raise ValueError(f"Cue {cue} of {root.name} does not match its hash")
        levels.validate_cue_level(entry)
    return catalog


def sync_directory(directory, fsync=os.fsync):
    """fsync a directory after a rename in it; filesystems without it (EINVAL) pass."""
    descriptor = os.open(directory, os.O_RDONLY | getattr(os, "O_DIRECTORY", 0))
    try:
        fsync(descriptor)
    except OSError as error:
        if error.errno != errno.EINVAL:
            raise
    finally:
        os.close(descriptor)


def write_atomic(path, text, fsync=os.fsync):
    """Temporary file fsync'ed, renamed over `path`, then the directory fsync'ed. A
    failure before the rename removes the temporary file and keeps the old one."""
    path = Path(path)
    descriptor, temporary = tempfile.mkstemp(prefix=".pack-", suffix=".tmp", dir=path.parent)
    try:
        with os.fdopen(descriptor, "w") as handle:
            handle.write(text)
            handle.flush()
            fsync(handle.fileno())
        os.chmod(temporary, 0o644)
        os.replace(temporary, path)
    except BaseException:
        if os.path.exists(temporary):
            os.unlink(temporary)
        raise
    sync_directory(path.parent, fsync)


def manifest_entry(pack_root):
    """(manifest path, manifest, entry name) when an installation manifest lists this
    set's pack.json, else None."""
    pack_root = Path(pack_root).resolve()
    if len(pack_root.parents) < 4 or pack_root.parent.name != "packs" or pack_root.parents[1].name != "music":
        return None
    install = pack_root.parents[3]
    manifest_path = install / "manifest.json"
    if manifest_path.is_symlink() or not manifest_path.is_file():
        return None
    manifest = json.loads(manifest_path.read_text())
    files = manifest.get("files") if isinstance(manifest, dict) else None
    name = (pack_root / "pack.json").relative_to(install).as_posix()
    if not isinstance(files, dict) or name not in files:
        return None
    return manifest_path, manifest, name


def text_digest(text):
    return hashlib.sha256(text.encode()).hexdigest()


def write_pack(root, text):
    """Write the new pack.json and keep the installation manifest consistent.

    The manifest's hash is only replaced when it vouches for the file being replaced:
    it equals the current pack.json (the installer's file, or one this command wrote and
    recorded), or it already equals the new text (a run that stopped after writing the
    manifest and before the pack.json; the measurement is deterministic, so a re-run
    produces the same text). Anything else means pack.json was changed by hand or the
    installation is damaged: the set is left alone. The manifest is written first, then
    pack.json, so an interruption leaves exactly that recoverable second case."""
    root = Path(root)
    listed = manifest_entry(root)
    if listed is not None:
        manifest_path, manifest, name = listed
        recorded, current, new = manifest["files"][name], digest(root / "pack.json"), text_digest(text)
        if recorded not in (current, new):
            raise ValueError("pack.json stimmt nicht mit manifest.json der Installation überein "
                             "(von Hand geändert?). Installation neu aufsetzen oder "
                             "aktualisieren, dann erneut versuchen.")
        if recorded != new:
            manifest["files"][name] = new
            write_atomic(manifest_path, json.dumps(manifest, indent=2) + "\n")
    write_atomic(root / "pack.json", text)


def rendering_beside(root, catalog):
    """The rendering a hybrid set was composed from, if it lies beside it unchanged."""
    supplement = catalog.get("supplement") if isinstance(catalog.get("supplement"), dict) else {}
    pack_id = supplement.get("pack_id")
    if not isinstance(pack_id, str) or not re.fullmatch(r"[a-z0-9][a-z0-9-]{0,47}", pack_id):
        return None
    try:
        render = load_pack(Path(root).parent / pack_id)
    except (OSError, ValueError, json.JSONDecodeError):
        return None
    if render.get("source_kind") != "soundfont-render":
        return None
    # The same composition: every rendered cue of the set came from the same MIDI file as
    # the rendering's (an installer run renders anew, so the Ogg hashes may differ).
    for cue, entry in catalog["cues"].items():
        if entry.get("source") in RECORDING_SOURCES:
            continue
        own, theirs = entry.get("midi_sha256"), render["cues"][cue].get("midi_sha256")
        if (own is None or own != theirs) and entry["ogg_sha256"] != render["cues"][cue]["ogg_sha256"]:
            return None
    return render


def apply_hybrid(root, catalog):
    render = rendering_beside(root, catalog)
    if render is not None:
        render = copy.deepcopy(render)
        add_render_levels(render, Path(root).parent / render["id"])
        gain = render["levels"]["render_gain_db"]
        rendered = {cue: render["cues"][cue]["loudness_lufs"] for cue in CUES}
        rendered_gain = {cue: render["cues"][cue]["gain_db"] for cue in CUES}
        source = render["id"]
    else:
        # Without the rendering: the gain from the rendered background cues the set holds,
        # and the recordings at the reference itself.
        measured = {cue: levels.measure_loudness(Path(root) / entry["file"])
                    for cue, entry in catalog["cues"].items() if entry.get("source") not in RECORDING_SOURCES}
        background = [measured[c]["loudness_lufs"] for c in BACKGROUND
                      if c in measured and measured[c]["loudness_lufs"] > levels.SILENT_LUFS]
        gain = 0.0 if not background else round(max(levels.GAIN_LIMITS[0], min(
            levels.GAIN_LIMITS[1], levels.REFERENCE_LUFS - levels.energy_mean(background))), 2)
        rendered = {cue: levels.REFERENCE_LUFS for cue in CUES}
        rendered_gain = {cue: 0.0 for cue in CUES}
        source = None
    for cue, entry in catalog["cues"].items():
        level = levels.measure_loudness(Path(root) / entry["file"])
        if entry.get("source") in RECORDING_SOURCES:
            level["gain_db"] = levels.recording_gain(level, rendered[cue], rendered_gain[cue])
        else:
            level["gain_db"] = levels.cue_gain(level, gain)
        entry.update(level)
    catalog["levels"] = {**levels.levels_record(gain), "matched_to": source}
    return catalog


def apply_pack(root):
    """Measure one set and write its gains into pack.json; returns the catalog."""
    root = Path(root)
    catalog = load_pack(root)
    if catalog["source_kind"] == "soundfont-render":
        add_render_levels(catalog, root)
    else:
        apply_hybrid(root, catalog)
    for entry in catalog["cues"].values():
        levels.validate_cue_level(entry)
    write_pack(root, json.dumps(catalog, indent=2, ensure_ascii=False) + "\n")
    return catalog


def pack_roots(path):
    """A set itself, or every set in a directory of sets; renderings first (hybrids use them)."""
    path = Path(path)
    if (path / "pack.json").is_file():
        return [path]
    roots = sorted(p for p in path.iterdir() if p.is_dir() and not p.is_symlink() and (p / "pack.json").is_file())
    if not roots:
        raise ValueError(f"No sound sets in {path}")
    def kind(p):
        try:
            return json.loads((p / "pack.json").read_text()).get("source_kind") != "soundfont-render"
        except (OSError, json.JSONDecodeError):
            return True
    return sorted(roots, key=lambda p: (kind(p), p.name))
