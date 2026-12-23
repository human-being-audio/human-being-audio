# Film score

Run `./film/music/render.sh` from the repository root on macOS with Xcode command line tools, CMake, Ninja and uv. It builds only the seven C++ engine libraries and their dependencies, runs the score with pinned Python packages, writes the music and stems, and tests the prints. The first run needs the CMake and Python dependencies cached locally or a network connection. No installed plug-ins, host, audio hardware, sample libraries or API keys are needed.

The output is `film/public/sound/music.wav` plus eight files in `film/public/sound/stems/`. For an Ableton Live remix, set 171.428571 BPM, leave Warp off and align all eight stereo clips at 1.1.1, unity gain. Keep the master print muted when playing the stems. The stems include the same stereo-linked mastering gain, so they sum to the print within 24-bit rounding. The transitions stem carries kick echoes, reversed reverb and the final chord delays.

The published score plays Tract Form 3, whose controls Tract Form 4 replaced, so `score.py` stops at the voice on the current checkout. To print it again, run it from the complete studio checkout at `de890abb7`. To play it on the current engine, choose a new preset and write new settings in `VOICE`.

## Arrangement

The 52 bars of F minor run 72.8 seconds. One beat spans 16,800 samples. Each bar spans 67,200 samples or 42 frames at 30 fps. The table uses zero-based bars. Add one for Live's display.

| Bar | What to listen for |
| --- | --- |
| 0 | Two bass voices trade the hook against the saw motif. |
| 4 | Kick Stencil plays Neuro Core 52. A filtered echo pulls the kick click to the sides. |
| 8 | Strike Body adds Neuro Crack 185Hz, Layered Neuro Clap, Razor Neuro Hat and percussion. |
| 12 | Tract Form opens and closes the vowel on sustained notes from Throat Formant. |
| 16 | Subprint answers with Bristol Chest Roller and a moving second filter. |
| 20 | HBA-2X9 stretches Saw Stack Cathedral through four chords. |
| 24, 26 | Play one HBA-2X9 stab phrase dry, then the same audio through Lumenverb's Breathing Vault at 69% mix. The source synth delay and reverb are off. |
| 28, 29, 31 | Play the drum phrase clean, then the Livecut Redux Cutter's wet bus with CutProc11 repeats and gates, then WarpCut Drill. |
| 32 | A pitched snare roll and reversed Lumenverb tail lift the chords. |
| 36, 40, 44 | Return to the hook, swap the bass voices, then move the melody up and answer it in stereo. |
| 48 | Resolve to the F minor chord, with space for the brand line. |

## Editing

- Change factory stems in `score.py` under `PALETTE`, using the exact JSON filenames without the extension. The score edits selected parameters on copies of these presets. Each MIDI tuple holds the beat offset, length in beats, MIDI note and velocity from 0 to 1. Edit the pitches in `HARMONY`, `HOOK`, `THEME` and `CADENCE`.
- Adjust the kit and bass ducking in `percussion()`, placement and sends in `mix()`, and shared gain in `master()`. Update `test_score.py` if moving the two listening comparisons. The test checks dry isolation, the processed sections, duration, true peak headroom and reconstruction.
- For a new device, link its engine in CMake and add the parser and engine setup in `perform.cpp`. The host drives the real engine with 64-sample blocks, splits at event boundaries, and removes reported latency. The engine performance is a separate recording from the editor footage. Visible presets are starting points, with musical edits and mix processing on the record.
- For a different tempo or duration, change the sample grid in both the Python arrangement and the C++ transport, plus the film timeline and tests. Preserve integer frame boundaries for the chapter cuts.

Two renders on the production Mac produced identical SHA-256 hashes for all nine WAVs. The instrumental measured −13.88 LUFS integrated and −1.60 dBTP in FFmpeg. Recheck after edits or encoding.
