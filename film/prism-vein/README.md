# Play a drum break in chords

An eight-minute walkthrough of Prism Vein 1.4.0 VST3 in Ableton Live Suite 12.2.7. One stereo recording supplies the rhythm. A second track sends MIDI directly to the effect. Move A flat down to G to hear F minor change to Fsus2, then leave the last bar empty to hear the stored chord come back. [Play the break](Play%20the%20break.txt) maps both Live Sets.

The break comes from [Breakbone](../breakbone/README.md), resampled to 150 BPM. Four bars take 6.4 seconds, or 192 frames. The edit reorders and repeats passages from a 180-bar performance. The setup shots use a separate recording and stills. The animated MIDI diagram shows the four chords at bars 45–48. The Blender tines illustrate harmonics, with deflection driven by the drum envelope.

## Recut from the recordings

Use the production Mac or restore the delivery archive first. Run from `film/` with uv, FFmpeg and ffprobe on PATH. Choose a new directory for each run. The scripts read the archive and need no voice service or Live installation to recut.

```sh
export PV_SOURCE="$HOME/Movies/HBA - Prism Vein Walkthrough/Source"
uv run --locked python prism-vein/recut.py build/pv-preview --preview
uv run --locked python prism-vein/recut.py build/pv
```

- [pictures.py](pictures.py) gives shot starts in seconds, the take, framing, labels and highlights. [framing.py](framing.py) reads the three 30 fps proxies and editor stills in `captures/`, the 288 PNGs in `plates/` and the archived Inter fonts. The preview gives a still per shot and contact sheets.
- [prism_score.py](prism_score.py) aligns `captures/master.wav` with picture using `captures/master.log`. The edit list counts four-bar phrases from zero. The clean mix keeps the same level target for each passage. Only the narrated mix ducks under speech.
- [narration.txt](narration.txt) lists start in seconds, take, cue index and spoken line. The two ElevenLabs Lily reads and alignments are `lily0/` and `lily1/`, each with `read.wav` and `cues.json`. A change of words needs a matching recording and an edit to [English.vtt](English.vtt).
- [recut.py](recut.py) makes two 1920×1080 movies with stereo 48 kHz sound, separate WAVs for voice and backing, both mixes, an SRT and a thumbnail. The optional English subtitles carry the lesson on both versions. [YouTube.txt](YouTube.txt) holds the title, description and chapter starts.

## Rebuild the illustration or Live Sets

To change the illustration, use Blender 5.2 and the archived four-bar envelope in `hits.npy`. The first command writes a scene with a new output path. Review the sequence before using it in a copy of the archive.

```sh
blender -b --python-exit-code 1 -P prism-vein/tines.py -- build/pv-art "$PV_SOURCE"
blender -b build/pv-art/Resonance.blend -a
```

[prism_sets.py](prism_sets.py) writes the two projects and a ZIP. It needs the archived `Funky break.wav`, Live 12 Suite's local clip templates and the Phase Weld template at `~/.cache/hba-media/work/phase-weld/template Project/template2.als` used by [live_set.py](../phase-weld/live_set.py). The first audio track in the template has Phase Weld. Build the Prism Vein preset reader with the [media tools](../../.claude/skills/hba-product-media/scripts/build_preset2state.sh) first.

```sh
uv run --locked python prism-vein/prism_sets.py build/pv-sets
```

Unzip and open Play the break with Prism Vein installed. Check bars 1, 5 and 12 for stored chords, incoming MIDI and the return to slot four. The longer Set adds the eleven automation lanes.
