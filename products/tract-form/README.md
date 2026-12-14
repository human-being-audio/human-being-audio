# Tract Form

Version 4.1.1 uses the original Tract Form product name and plug-in ID. The 100 factory presets include 44 playable patterns. It reads the preset and session format from the 4.0 and 4.1.0 prototypes. VST3 hosts that implement class migration can replace the numbered prototype. Live 12.4.17 did not automatically replace the prototype during recovery. For prototype projects, save the sound in the numbered build and open it in Tract Form. Earlier engines and their factory bank have been superseded.

## Play

Load Mouthprint on a MIDI track, set the tempo to 172 BPM and sustain MIDI note 41. The opening phrase takes two beats. Try Giant to lower the formants and Smile to move the vowel forward. Choose Snow Choir for chords or Spit Kit for short, velocity-sensitive notes.

- Drag the ribbon horizontally for throat size and vertically for focus. The front shows the current vowel and the partials of the selected voice. The projected lines describe the model’s formant envelope over the phrase. They do not measure post-effects audio.
- Drag the constellation horizontally to morph between paired, neighbouring, mirrored and shared noise sources. Drag vertically for FM amount. Each of the eight pairs has its own centre offset, bandwidth, skirt, voiced gain and noise gain.
- Draw on Jaw, Tongue, Breath or Level in Fseq. Sync follows the transport, Retrig restarts a loop on a note and Once holds its last value. Lower Depth to blend in the static Mouth position. The general-purpose Motion modulators remain independent.

## Pattern

Hold one key for Riffs or Melodies. Sequence plays intervals from your last key. Hold a chord for Arps. Up, Down and Pendulum walk the notes you hold, then apply the interval at each step. Off returns control to the keyboard. Pattern controls the notes while Fseq controls the articulation.

Draw up to 16 steps in the upper lane (±24 semitones) and accents in the lower lane. Zero velocity creates a rest. Use the step arrows to edit one pitch or velocity precisely. Set the length, gate and swing by ear. Rate follows the host tempo from quarter notes to thirty-seconds, including eighth and sixteenth triplets.

Search the library for a style, a suggested tempo or a category. Loading a patch leaves the project tempo alone. Try these starting points.

| Patch | Style | BPM | Play |
| --- | --- | ---: | --- |
| Jungle Telegraph | Jungle | 166 | Hold MIDI 41 and turn Jaw |
| Wrong Number | Tech house | 126 | Hold a low note and shorten Gate |
| Prism Runner | Synthwave | 112 | Hold F, A♭, C and E♭ |
| Mirage FM | Dreamwave | 94 | Hold MIDI 41 for two bars |
| Angel Station | Dreamstep | 142 | Hold a low note and raise Bloom |
| Goodnight Earth | Ambient | 76 | Hold a note for four bars |

## Capture in Live 12

1. Load the VST3 and open the device’s [sidechain controls](https://help.ableton.com/hc/en-us/articles/209775325-Sidechaining-a-third-party-plug-in). Under **Audio From**, select a vocal or drum track.
2. Choose Ventriloquist. In Fseq, select **1 bar**, start Live’s transport and hold a note. Raise **Follow** to 100% to hear the input’s articulation. Silent input at full Follow silences the voice.
3. After a complete bar with signal, click **Capture last cycle**. The latest complete audible cycle becomes four editable 64-point curves. Depth goes to 100% and Follow goes to zero. When modulation targets Follow, the button reads **Capture + unlink Follow** and removes those routes in the same undo step. Release or mute the source and play another note to hear the stored phrase.
4. Save the patch or the Live set to keep the curves. The audio stays on the source track. For drag-out WAV, capture first or set Follow to zero and remove any active routes to it.

The sidechain analyser uses 16 bands to estimate two vowel regions, high-frequency consonant energy and level. It can capture without a MIDI note. A seek discards a partial take. Disconnecting the sidechain or changing the length clears the rolling take. The saved curves remain. The analyser transfers articulation, with MIDI supplying pitch. Expect consonants and rapid words to lose detail, especially at longer cycle lengths.

## Engine

Each of 12 voices has eight band-limited harmonic clusters. Finite geometric sums evaluate the two slopes of each peak up to the frequency limit. Each of eight independent filtered noise sources provides audible breath and a bounded modulation signal. The sub follows the played note. The engine and visualisation share the same vowel landmarks, peak profiles and routing weights.

The [FS1R manual](https://data.yamaha.com/files/download/other_assets/5/333335/FS1RE1.PDF#page=10) inspired the voiced and unvoiced pairing. This instrument uses four gestures across the pairs and has no Yamaha patch or sequence import.

## Local build and audition

From this directory on macOS, with the studio build dependencies installed, run

```sh
cmake --preset dev -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build --preset dev
ctest --preset dev
python3 tools/assign_macros.py --check
build/dev/tools/tf-render --preset presets/00-mouthprint.json --phrase held --bpm 172 --seconds 3.4 --out /tmp/mouthprint.wav
```

The renderer also plays bass, lead, chord, keys, pluck and four-bars (a sustained MIDI 41) phrases. It renders without a sidechain.
