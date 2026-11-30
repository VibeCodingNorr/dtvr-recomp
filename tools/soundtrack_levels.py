# SPDX-License-Identifier: GPL-3.0-only
"""Playback gains of Ogg sound sets (recomp, not in rally.exe; docs/soundtracks.md "Levels").

Loudness is EBU R128 integrated loudness (ITU-R BS.1770 K-weighting with gating), measured
with FFmpeg's ebur128 filter, and the true peak of the same pass. A set is played so that
its background cues g0-g5 sit at REFERENCE_LUFS on energy average: about 8 LU below the
original effects as the game plays them (snd/fx WAVs, 11,025 Hz mono duplicated to both
channels: -11 to -13 LUFS integrated). All cues of one rendering get the same gain, so the
levels the MIDI music gives its cues stay as composed, except that no gain lifts a cue's
true peak above PEAK_CEILING_DBTP (a loud cue is then raised less: on the German MIDI
music only the robbers' e2 and the event cues). A recording (CD or release Ogg) gets the
gain that makes it as loud as the rendered cue it replaces plays. The Ogg files are never changed: the gains are stored
in pack.json (per cue "gain_db") and applied while playing.
"""

import math
from pathlib import Path
import re
import subprocess

REFERENCE_LUFS = -20.0
PEAK_CEILING_DBTP = -1.0
GAIN_LIMITS = (-30.0, 20.0)  # also enforced by the game's catalog reader
METHOD = "EBU R128 integrated loudness and true peak (FFmpeg ebur128)"
BACKGROUND = [f"g{i}" for i in range(6)]
SILENT_LUFS = -70.0  # ebur128's floor: no gated block (silence or shorter than 400 ms)


def parse_ebur128(text):
    """Integrated loudness (LUFS) and true peak (dBFS) from the filter's summary."""
    summary = text[text.rfind("Summary:"):] if "Summary:" in text else text
    loudness = re.search(r"I:\s*(-?[0-9.]+|-inf)\s*LUFS", summary)
    peak = re.search(r"True peak:\s*Peak:\s*(-?[0-9.]+|-inf)\s*dBFS", summary)
    if not loudness or not peak:
        raise ValueError("No EBU R128 summary in the FFmpeg output")
    def value(match, floor):
        return floor if match.group(1) == "-inf" else max(floor, float(match.group(1)))
    return {"loudness_lufs": value(loudness, SILENT_LUFS), "true_peak_dbtp": value(peak, -120.0)}


def measure_loudness(path):
    result = subprocess.run(["ffmpeg", "-nostdin", "-hide_banner", "-nostats", "-i", str(path),
                             "-af", "ebur128=peak=true", "-f", "null", "-"],
                            check=True, capture_output=True, text=True, timeout=600)
    return parse_ebur128(result.stderr)


def energy_mean(values):
    return 10.0 * math.log10(sum(10.0 ** (v / 10.0) for v in values) / len(values))


def clamp_gain(gain, true_peak):
    gain = min(gain, PEAK_CEILING_DBTP - true_peak)
    return round(max(GAIN_LIMITS[0], min(GAIN_LIMITS[1], gain)), 2)


def render_gain(levels):
    """The gain of a rendering: its background cues (energy average) at the reference.
    `levels` maps every cue to its measurement."""
    background = [levels[cue]["loudness_lufs"] for cue in BACKGROUND
                  if levels[cue]["loudness_lufs"] > SILENT_LUFS]
    if not background:
        return 0.0
    return round(max(GAIN_LIMITS[0], min(GAIN_LIMITS[1], REFERENCE_LUFS - energy_mean(background))), 2)


def cue_gain(level, gain):
    """The rendering's gain for one cue, held back where its true peak would pass the ceiling."""
    return clamp_gain(gain, level["true_peak_dbtp"])


def recording_gain(recording, rendered_loudness, rendered_cue_gain):
    """A recording as loud as the rendered cue it replaces plays (its loudness plus its gain)."""
    if recording["loudness_lufs"] <= SILENT_LUFS or rendered_loudness <= SILENT_LUFS:
        return clamp_gain(rendered_cue_gain, recording["true_peak_dbtp"])
    return clamp_gain(rendered_loudness + rendered_cue_gain - recording["loudness_lufs"],
                      recording["true_peak_dbtp"])


def levels_record(gain):
    return {"method": METHOD, "reference_lufs": REFERENCE_LUFS, "peak_ceiling_dbtp": PEAK_CEILING_DBTP,
            "background": BACKGROUND, "render_gain_db": gain}


def validate_cue_level(entry):
    """Optional per-cue fields; absent in sets built before the levels round."""
    if "gain_db" not in entry:
        return
    for key in ("gain_db", "loudness_lufs", "true_peak_dbtp"):
        value = entry.get(key)
        if type(value) not in (float, int) or not math.isfinite(value):
            raise ValueError("Invalid soundtrack level")
    if not GAIN_LIMITS[0] <= entry["gain_db"] <= GAIN_LIMITS[1]:
        raise ValueError("Soundtrack gain out of range")


def main(argv=None):
    import argparse
    parser = argparse.ArgumentParser(
        description="Add measured playback gains to existing Ogg sound sets (pack.json only; "
                    "docs/soundtracks.md \"Levels\").")
    parser.add_argument("--apply", type=Path, nargs="+", required=True, metavar="PATH",
                        help="a set (directory with pack.json) or a directory of sets, e.g. DATA/music/packs")
    args = parser.parse_args(argv)
    from soundtrack_apply import apply_pack, pack_roots
    failed = False
    for path in args.apply:
        try:
            roots = pack_roots(path)
        except (OSError, ValueError) as error:
            print(f"{path}: {error}")
            failed = True
            continue
        for root in roots:
            try:
                catalog = apply_pack(root)
            except (OSError, ValueError, KeyError, subprocess.SubprocessError) as error:
                print(f"{root.name}: nicht geändert: {error}")
                failed = True
                continue
            matched = catalog["levels"].get("matched_to")
            gains = ", ".join(f"{cue} {catalog['cues'][cue]['gain_db']:+.2f}" for cue in BACKGROUND)
            print(f"{root.name}: Pegel eingetragen (Grundgain {catalog['levels']['render_gain_db']:+.2f} dB; {gains} dB"
                  + (f"; Aufnahmen an {matched} angeglichen" if matched else "") + ")")
    return 1 if failed else 0


if __name__ == "__main__":
    raise SystemExit(main())
