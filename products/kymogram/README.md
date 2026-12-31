# Kymogram

Twelve-voice sampler synthesizer with a vintage converter and a morphing z-plane filter (`VST3`, `AU`, `CLAP`, `Standalone`).

## Drag audio from Ableton Live 12

Drag an audio clip by its title from Session or Arrangement, or a file from Live's browser, anywhere onto Kymogram. The waveform shows the source filename before you release. Kymogram loads up to the first 30 seconds and saves the audio with the session. If selecting the audio track hides Kymogram, turn off **Settings → Plug-Ins → Auto-Hide Plug-In Windows** in Live.

In Live 12.4.17 on macOS, a clip drag gives the VST3 the original audio file, even for a short cut. To keep a trim, warp or pitch edit, select the range in Arrangement, choose [Consolidate](https://www.ableton.com/en/manual/arrangement-view/#consolidating-clips) (Cmd+J on Mac, Ctrl+J on Windows) and drag the resulting clip. Consolidate creates a new file before track effects.

## Sample engines

Open **Engine** beside **Time**, choose **Chromatic** or **Slice** and play a new note.
Each note keeps the source and engine it started with. The caliper still sets the window.
Wavescan and Loop Synth use Classic even when another engine is selected.

| Engine | What to try |
| --- | --- |
| Classic | Trim the loop seam, then compare Varispeed, Stretch and Beats. This is the default for existing sounds. |
| Granular | Drag Size across the waveform, select three Taps and pull the Spacing handle apart. Raise Spread to pan individual grains. The moving marks show the grains that played. |
| Additive | Lower Partials on the right edge of the picture, then drag the strongest track to shift the remaining tones together in Hz. Turn Noise down to hear only the pitched bank after the attack. |
| Spectral | Drag Low and High to bracket a band and raise Sift to keep just its peaks. Blur extends their tails. Comb follows the note. |

The three new engines play stereo through the converter and z-plane filter. Speed and Fit move
the playhead independently of the note's pitch. At zero Speed, move Start to scrub or choose
**Engine → Scrub → 1 bar** to sweep the source in sync. While you play, pick **2 bars** in
Scrub to slow the sweep or click **Ramp ↑** to reverse it. Size stays within reach.
At zero Speed, Classic Beats uses Stretch grains so you can scrub back through a hit.
Freeze pins the head
to the leading edge, so moving Start scrubs the sound. Classic owns the interpolation, crossfade
and Time mode controls. The new engines handle their own joins. If an Additive cut contains no
complete analysis frame, it reads the audio inside that cut at the note's pitch to keep sound
from outside the selection out of the loop.

The matrix has **21 new destinations**. Granular has eight, Additive and Spectral have seven
each and share Formant. Taps and Taper step between choices. Drag a source onto a value, or
Alt-drag to set its depth. Automate these controls directly or use a macro to move them together.
Engine selection can also be automated.

A loaded stereo recording keeps both sides for the new engines and a mono mix for Classic.
The session contains the audio and its Additive analysis. A missing or damaged analysis is rebuilt
from the audio. Missing parameter rows take their defaults when an older session opens.
The 24 built-in sources share one set of analyses across instances in the same process.

## Play the new factory sounds

The original 60 programs keep their numbers. Open the library from the top bar and pick an
engine category. Each has eight sounds. **Macro 1** always moves the selected engine, and
each preset has a separate mod wheel gesture. The samples are built in.

| Category | Try this | Then play |
| --- | --- | --- |
| Granular · 061–068 | Hold **Glass Spindles** and turn Threads to separate the choir into three streams. | Play **Roller Bearings** from MIDI 60 up. Push the wheel to slow each slice and turn Flam to split the hits. |
| Additive · 069–076 | Play soft and loud chords on **Copper Keys**. Velocity brings out more partials and Stretch pulls them apart. | Play a legato bass line on **Hollow Reese** and move the wheel through the odd and even harmonics. |
| Spectral · 077–084 | Hold **Blue Hour** and turn Isolate to strip the choir back to its strongest peaks. | Hold one low note on **Sunken Ninth**. Turn Surface to lift the formants while the chord stays at the same pitch. |

## Highlights
- **24 sources or your own sample:** Twelve 64-frame scan tables (Formant Choir to Synth String) and twelve samples (Minor 9 Stab, Jungle Break, Reese Sub, Vocal Chop and more), or drop an audio file anywhere on the editor or press `LOAD`: up to 30 s, its pitch detected, up to 16 slices placed on its transients, and the sample saved inside the session.
- **Loop windows in four play modes:** `Chromatic`, `Wavescan` (smooth or stepped through a scan table's frames), `Slice` (up to sixteen slices from C4) and `Loop Synth`, played `Forward`, `Reverse`, `Ping-Pong`, `Step` or `One Shot`, with a crossfaded seam, zero-crossing lock, Freeze, Start Random and Velocity to Start; slices found by spectral flux on the transients.
- **Classic time modes** — `Varispeed` (tape: pitch follows Speed), `Stretch` (grains at the key's pitch along a time head, WSOLA-aligned, from the 90s samplers' ringing splice at Smooth 0 to seamless at 100%) and `Beats` (each hit kept whole on its transient, the gap filled by its looped tail), with Speed from 0 to 400% smoothed for automation, `Fit` to 1 beat to 16 bars of the host's tempo, and a time map that draws the grains the engine plays. Slices play gated or whole, choke the one before, and fade into their end.
- **A converter you play:** every voice through its own sample-and-hold clock (4 to 48 kHz), 6- to 24-bit quantiser with optional µ-law, `Hold`, `Linear`, `Cubic` or `Sinc` interpolation, `Butterworth`, `Warm 12 dB` or `Raw` reconstruction filter, preamp and sub-octave.
- **Morphing z-plane filter:** sixteen pole-and-zero models (`Peak Morph` to `Allpass Warp`), 6- or 12-pole, morphed, swept, transformed and driven per voice, with keytrack, its own envelope and velocity.
- **The caliper:** the whole source with the loop window's jaws (drag across for Start, up and down for the converter's clock, wheel for length), the crossfade and every voice's playhead as they play, slices or the scan table's frames in depth, the z-plane map and response over the live spectrum, the converter's staircase, voices and a stereo scope; `PLAY`, `HOLD`, a chord button and `WAV` drag-out of the current sound.
- **Bus and space:** bus drive, ensemble, a tempo-synced ping-pong dub delay and a Shimmer Room, then output and limiter.
- **Modulation & workflow:** 84 factory presets in twelve categories with eight level-compensated macros each, four LFOs and two function generators with drawable shapes, a 32-slot via-scaled matrix with per-route response maps, MPE, level-bounded `Mutate`, MIDI CC Learn, Undo/Redo and A/B compare.

## Building
```bash
cd products/kymogram
cmake --preset dev -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build --preset dev
ctest --preset dev
```

## Measured CPU and memory

Measured on 17 December 2026 on an Apple M4 Max, native arm64 `dev` build. The figures below
are wall time inside `Engine::process` as a percentage of the audio time available to one
callback. At 48 kHz and 128 frames, 100% is 2.67 ms. The editor, plug-in wrapper, host and
other tracks are outside the measurement.

Jungle Break, 32 kHz converter, default engine settings, 2× Quality, no matrix routes.
The notes start together at MIDI 54 and ascend by semitones. Each column gives the median
of three runs of 1,000 blocks, including the first block. No block missed its deadline in these runs.

| Engine | 1 voice mean | 4 voices mean | 12 voices mean | 12 voices p99 |
| --- | ---: | ---: | ---: | ---: |
| Classic | 1.8% | 2.9% | 6.2% | 6.7% |
| Granular | 2.3% | 5.2% | 14.1% | 18.1% |
| Additive | 2.1% | 4.4% | 11.6% | 13.5% |
| Spectral | 2.7% | 6.7% | 18.9% | 22.9% |

**Rapid edits at 64 frames can overrun.** In a second run the converter was at 48 kHz,
Tune at +7 semitones and Start jumped every block. Granular used eight taps, 2 ms grains and
Density 10. Additive used 256 partials. Spectral used Blur, Sift and Comb. The 12-voice
results below include all 3,000 blocks per engine in the missed count.

| Engine | Mean | p99 | Missed blocks |
| --- | ---: | ---: | ---: |
| Classic | 6.4% | 7.8% | 0 |
| Granular | 143.7% | 201.7% | 2,803 |
| Additive | 12.6% | 16.6% | 0 |
| Spectral | 28.7% | 39.9% | 3 |

With four voices the same stress settings met every deadline in this run. For dense live
parts, reduce Taps or Density, avoid jumping Start every block or play fewer simultaneous
notes. The Granular picture says THINNED when the live engine drops grain starts to save time.
WAV drag-out and host bounces flagged as offline lift that limit.

With the vault warm, constructing and preparing a fresh twelve-voice engine requested **15.04 MiB
at 48 kHz**, **18.25 MiB at 96 kHz** and **24.71 MiB at 192 kHz**. All three engines are ready
in each voice. These figures count C++ heap requests on the preparing thread. They exclude
allocator overhead, the editor, loaded files and shared factory data. The 24 factory Additive
models account for **2.60 MiB** together, once per process. User sample storage grows with
duration, rate and channel count.

To repeat the measurements in `products/kymogram` after configuring `dev`, close other
CPU-intensive work and run the following.

```bash
cmake --build --preset dev --target vn-measure
for trial in 1 2 3; do build/dev/tests/vn-measure; done
```
