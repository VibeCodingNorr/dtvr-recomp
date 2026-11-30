# Preparing complete Ogg sound sets

Status: offline pack building, verification and optional installer integration
are implemented. The game window now supports [native Ogg playback and F8
soundtrack selection](native-music.md). Original media and SoundFonts are supplied by the user.

## Contents and styles

Every pack contains all **25** original MIDI cue identities: `a1`, `e1`–`e11`,
`f1`–`f3`, `g0`–`g5`, `i`, `s`, `z1`, `z2`. This includes `g2`, the full intro,
winner music and short cues absent from the six recovered CD recordings.

| Option | Rendering | Limitation |
| --- | --- | --- |
| `classic` | Supplied bank with fixed reverb/chorus settings. | Not authenticated Roland or other historical hardware. |
| `dry` | Same bank with reverb and chorus disabled. | A mix variant, not a different hardware emulation. |
| Another supplied bank | Another complete pack rendered with a compatible SF2/SF3 bank. | Instrument mapping needs validation. |
| Base plus overlay | Repeat `--soundfont`, base first. | A small GS extension bank is not a complete GM bank by itself. |

The runtime contract is Ogg-only. MIDI and synthesis run during preparation; a
pack contains neither MIDI files nor SoundFont samples. No banks are downloaded
automatically. Names/hashes identify inputs without becoming runtime dependencies.

## Build independently

Requires Python 3, FluidSynth, FFmpeg with `libvorbis`, ffprobe and a compatible
user-supplied bank. Use your own extracted MIDI directory and an external output:

```sh
python3 tools/build_soundtrack.py \
    --midi-dir /path/to/extracted/program/snd/midi \
    --soundfont /path/to/bank.sf2 \
    --output /path/to/soundtrack-packs/my-gm-classic \
    --pack-id my-gm-classic --name "My GM bank — Classic" --style classic
```

Repeat with a new output/ID and `--style dry`, or another bank, for alternatives.
Existing packs are never overwritten; destinations inside the checkout, including
through symlinks, are rejected. Failed renders clean up staging. Identical MIDI
sources render once per pack and are copied under separate cue IDs; all eight
identical short-cue files remain distinct catalog entries.

## Build from the ISO

```sh
python3 tools/install.py --iso /path/to/game.iso \
    --output /path/to/new/installation \
    --soundfont /path/to/bank.sf2 \
    --music-pack-id my-gm-classic --music-pack-name "My GM bank — Classic" \
    --music-style classic
```

The installer imports the original files, prepares supported CD regions, renders
the selected pack, then builds/tests the native installation. The pack is placed
at `data/music/packs/my-gm-classic/` and listed/hashed in the installation manifest.
Original MIDI music is prepared by default. Without `--soundfont`, the CLI and
GUI try known system GM-bank locations, including FluidR3 GM and distribution
`default-GM` banks. No bank is bundled or downloaded. If no readable bank is
found, select/provide one; installation does not silently substitute the six
incomplete CD recordings. `--no-music` (GUI: **Musikvorbereitung überspringen**) explicitly
skips MIDI rendering while retaining supported CD recordings as archival imports.
Updates preserve existing music packs and do not change the user's playback switch.
Automatic bank discovery is a bounded header check; preflight and rendering
perform the existing hash, preset and output verification.

These are the original compositions and recovered cue identities. Instrument
timbre depends on the supplied bank; a particular historical playback device
has not been identified. Classic/Dry and other banks are optional alternatives.
Additional independently built packs can live under
the external installation's `data/music/packs/`; the game discovers complete packs on startup.

## Catalog and timing

`pack.json` records schema/ID/name/style, ordered bank hashes, synth/encoder
versions, settings, original MIDI hashes and output hashes. All cues map to safe
relative `cues/<id>.ogg` paths. `background_order` is `g0` through `g5`. Provisional
CD matches are not silently substituted and original CD track IDs are not invented.

Ogg output is 44,100 Hz stereo Vorbis, quality 6, encoded once from floating-point
WAV with synth gain 0.2. Rendering uses sample-driven timing, one synth CPU worker,
fixed polyphony/effects settings and an empty synth config instead of inherited
user settings. Byte-identical output across different synth/codec versions is not
promised; versions and inputs are recorded.

- `nominal_end_seconds` is original SMF tempo-map/end-of-track time, not stopwatch
  verification of Windows MCI playback.
- `media_duration_seconds` adds exactly two seconds for note release/reverb.
  Rendering is padded/bounded to that length; leading/internal MIDI silence stays.

Native playback triggers completion at the nominal end, without adding two
seconds to every background change. Overlapping tails and all original animation
boundaries still need integration. The catalog marks original hardware and
playback timing as unverified. `loop` is false; background cycling is not an
infinite loop of the same piece.

The original `e11` produces a missing-note-off warning with the tested synth.
FluidSynth releases those notes at EOF; the catalog records
`missing_note_off_at_eof`. Instrument errors or missing presets fail the build.
Each rendered Ogg is probed for codec/channels/rate/duration and fully decoded
before the pack is published.

## Levels

User decision (2026-11-30, round audio-levels): the CD recordings of a cd-hybrid set
were mastered about 14 LU louder than the MIDI renderings (measured on the German sets:
recordings -10 to -14 LUFS, renderings -27 to -35 LUFS integrated), so the music
covered the effects (the elephant of a computer takeover was inaudible) and jumped in
level between recorded and rendered cues. rally.exe offers no evidence about the
original balance: it sets wave and MIDI output to full volume (seg5:2164 / 2194) and
calls no mixer API; the player's sound-card mixer decided.

The build tools therefore measure every cue and store a **playback gain** per cue in
`pack.json` (`tools/soundtrack_levels.py`); the Ogg files stay untouched, CD and
release copies stay 1:1.

- **Method:** EBU R128 integrated loudness (ITU-R BS.1770 K-weighting with gating)
  and the true peak, both from one pass of FFmpeg's `ebur128=peak=true`. Integrated
  loudness, not RMS, because it compares very different material (CD masters,
  synthesised MIDI, 8-bit effect samples) the way listeners do.
- **Reference:** the energy average of a rendering's background cues g0–g5 is set to
  **−20 LUFS**. The game's effects (snd/fx WAVs as played: 11,025 Hz mono on both
  channels) measure −11 to −13 LUFS (elefant −12.3, sfx08 −11.1, lachen01 −12.8,
  schlaf01 −13.0; the voice z.wav −15.4), so the background lies about 8 LU below
  the effects, within the requested 6–10 dB.
- **Rendering:** one gain for all cues, so the MIDI music's own relations between
  cues stay as composed; a cue whose true peak would pass **−1 dBTP** gets less
  (German rendering: +8.92 dB, the event cues +6.6 to +7.4 dB, the robbers' e2 +2.9 dB).
- **Recording (CD or release Ogg):** the gain that makes it as loud as the rendered cue
  it replaces plays (German cd-hybrid: g0 −3.68, g1 −5.38, g3 −7.38, g4 −10.58,
  g5 −15.38 dB), also kept below −1 dBTP.
- **Catalog:** per cue `gain_db` (−30 … +20 dB), `loudness_lufs`, `true_peak_dbtp`;
  per set `levels` (method, reference, ceiling, the rendering's gain). A
  cd-hybrid built from a rendering without levels measures that rendering itself.
- **Older sets** (without `gain_db`) keep working and play at 0 dB, as before. They
  are not measured at run time: that would decode every cue (about 30 minutes of
  audio) on each start or need a cache next to the installation, whose files the
  manifest verifies. Building the sets again (the installer renders them on every
  install or update) adds the gains, and so does the command below.
- **Playback:** `MusicTrack::gainDb` from the catalog (src/music_catalog.cpp) is
  applied in `MusicStream::render` with the music level (`[Audio] MusicVolume`);
  the factor is computed when a cue is loaded, the audio callback only multiplies
  and keeps the sample range. Music stays presentation only; no random number is
  involved.

### Adding the levels to an existing installation

Sets built before this round (an installation, or a `data` directory used with
`--data`) get their levels in place without rendering anything again:

```sh
python3 tools/soundtrack_levels.py --apply /path/to/installation/data/music/packs
```

A single set (`.../packs/cd-hybrid`) works too. The command (`tools/soundtrack_apply.py`)
measures every cue with FFmpeg (about 20 s for two sets) and writes `gain_db`,
`loudness_lufs`, `true_peak_dbtp` and `levels` into `pack.json` through a temporary file
and a rename; the Ogg files are not touched. It refuses a set whose `pack.json` fails
validation (identity, all 25 cues as local files, their Ogg hashes, existing level
fields) and leaves it unchanged. Renderings are done first; a cd-hybrid or
release-ogg-hybrid set matches each recording to the rendering it names as its
supplement when that rendering lies beside it with the same MIDI (or Ogg) hashes
(`levels.matched_to`). Without it the set's rendered cues get the gain from the
rendered background cue it holds (g2) and each recording is set to the reference
−20 LUFS itself (`matched_to` null). Running it again measures again and writes the
same values. The game reads the new levels at its next start.

The installation manifest hashes every installed file, `pack.json` of the sets the
installer built included (`tools/installation_manifest.py` `files`; `soundtrack_packs`
only lists ids and directories), so a changed `pack.json` would fail
`verify_installation` and block an update. The command therefore also writes the new
hash of that `pack.json` into `manifest.json` when the manifest lists it (atomically,
nothing else changes) — but only while the manifest vouches for the file it replaces:
the recorded hash must equal the current `pack.json` (the installer's file, or one this
command wrote and recorded) or already equal the new text. Otherwise `pack.json` was
changed by hand (or the installation is damaged) and the set is left alone with a
message; reinstalling or updating the installation restores a consistent state. The
manifest is written before `pack.json`, so an interrupted run leaves the manifest
holding the new hash and the old file; the measurement is deterministic, so running
the command again produces that same text and completes. (If FFmpeg was updated in
between and measures differently, the run is refused like a hand edit.) Sets the manifest does not list (added by hand) are local files
that an update keeps as they are. Tests: `tests/test_soundtrack_apply.py`.

On the German sets of a test installation (copies) it wrote: rendered-gm +8.92 dB
for every cue except the event cues (+6.6 to +7.4 dB, e2 +2.9 dB); cd-hybrid matched
to rendered-gm (same MIDI, newer render): recordings g0 −3.68, g1 −5.38, g3 −7.38,
g4 −10.58, g5 −15.38 dB, rendered cues as rendered-gm.

Measured at the device (SDL disk audio, background g0 from a loaded game, effects
off): before, cd-hybrid −18.3 dBFS RMS against rendered-gm −31.6 dBFS; with the
gains −21.8 and −21.0 dBFS, the elephant (−15.6 dBFS RMS) clearly above both.
Tests: `tests/test_soundtrack_levels.py` (parsing, gains, ceiling, a generated
tone through FFmpeg), the levels fixture of `tests/music_fixture.py` /
`tests/music_test.cpp` (catalog field, range, playback at −6 dB) and
`tests/audio_mix_test.cpp`.

## Verify without MIDI or banks

```sh
python3 tools/build_soundtrack.py --verify /path/to/soundtrack-packs/my-gm-classic
```

Verification checks the 25 required IDs, local paths, hashes, timing and full
decoding. It uses ffprobe/FFmpeg but does not load FluidSynth, banks or MIDI.
These are preparation/diagnostic tools; the game uses libvorbisfile for native decoding.

Synthetic `tests/test_soundtrack.py` checks completeness, reuse, missing cues,
unsafe IDs/paths, invalid timelines, tampering and failed-render cleanup. Set
`DTVR_TEST_SOUNDFONT` to an explicit bank to also render generated test MIDI.

Two local complete sets were prepared using the supported original files and the
available FluidR3 GM bank: `fluidr3-gm-classic` and `fluidr3-gm-dry`. Their files
remain external, not repository/release contents or authentic hardware claims.

Next: listening checks, remaining original transition boundaries and a broader
[ESC settings interface](pause-menu.md). F8 selection and streaming are implemented.
A CD-hybrid set remains experimental
because source boundaries/timing are unverified; its short recorded intro must
not blindly replace the full intro. See [music research](music-research.md) and
[FluidSynth's file renderer](https://www.fluidsynth.org/api/FileRenderer.html).
