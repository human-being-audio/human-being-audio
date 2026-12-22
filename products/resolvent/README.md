# Resolvent

**Phase-locked partial mover: every partial glides into the harmony you choose, with echoes that resolve into it.**

Resolvent is a real-time stereo audio effect (VST3, AU, CLAP, Standalone; JUCE 9 + Visage 1.0 on `hba_studio_kit`) that retunes what goes through it by moving its partials, not its waveform. Breath, noise and drum hits are not partials, so they stay exactly where they were.

![Resolvent Interface](press/screenshots/resolvent-interface.png)

## How it works

- **Analysis**: a Hann STFT of about 85 ms (`law::fftSizeFor`: 4096 points at 44.1/48 kHz, 8192 at 88.2/96 kHz) at 4× overlap. Latency is one window plus the limiter's 1.5 ms look-ahead.
- **Partials** (`engine/src/mover.h`): local maxima standing at least Focus's threshold (7–24 dB) above the log-mean of the spectrum around them, their frequencies from the phase advance between frames.
- **Transport** (`core/include/cn/dsp_law.h`): each partial's amplitude is shared out among the target's tones within its Reach by the monotone 1-D optimal-transport coupling (Henderson & Solomon, DAFx 2019), energy kept, the larger share favoured so a moved chord stays clean.
- **Moving**: each partial's main lobe moves whole by whole bins with a phase rotation that carries the exact shift from frame to frame (Laroche & Dolson, WASPAA 1999), so each partial keeps its shape and a hit is not smeared ahead of itself. At rest a frame comes out exactly as it went in.
- **Targets**: 22 note sets on any root or Custom (`law::notesSet`: the notes the Field's lanes and keys put in, held in Custom Notes), a harmonic series (with Odd), the chord MIDI holds, or the sidechain's partials.
- **Stack**: each partial is also sung at the target's tones nearest a voicing's intervals from where it lands (`law::voiceHz`), the partial and its voices sharing its energy; Spread pans the voices (constant power), Bloom glides each up from the partial, Strum brings them in one after another, Drift wanders each a few cents, and Shade tilts them by their interval.
- **Echo**: a loop whose repeats go back through the mover, each moving further (Resolve), climbing (Climb) and darkening or thinning (Echo Tilt, never above 0 dB a pass), with Ping-Pong and Duck; the host is told the tail.
- **Output**: Low Guard (nothing below it moves or echoes), a 1 kHz tilt, width, a sample-aligned dry mix and a 4× true-peak limiter.
- **Modulation**: four Motion modulators, Env, Key, Bend, Wheel, Pressure and eight macros, through a 32-slot matrix with per-route response curves and Via scaling.
- **100 factory presets** (`tools/generate_presets.py`), each with eight macros written for it (`tools/assign_macros.py`) and audited with the `hba-preset-macros` skill.

Every picture in the editor reads the same laws the engine plays (`cn/dsp_law.h`), and the truth tests in `tests/` measure the engine against them.

## Play the Field with MPE

Load **MPE Glass Keys** on a pad or select **Pad** under Audition. On Target, leave **MIDI notes set the target** enabled and turn **MPE In** on. This session switch follows you through preset changes. Use a lower zone, with master controls on channel 1 and a channel per key on 2–16. The default pitch ranges are ±2 and ±48 semitones respectively.

Hold F, A♭ and C. Press into A♭ and bend it up to A. Watch its lanes move in every octave while F and C stay put. Slide up the A to bring out its high partials, then down to put the weight in its low ones. The pedal holds the last bend and colour. Lift speed sets how long a lane takes to let go, from 380 ms to 95 ms. After the last finger lifts the saved target returns. Ordinary MIDI retains the original chord latch.

Try **MPE String Pull** for a staggered upper harmony, or **MPE Reese Choir** over a bass line. Its guard leaves the low end in place as you move the upper partials. In Harmonics the lowest finger owns the single harmonic series. Sidechain still listens to the other track. Pressure and slide change how strongly a tone attracts partials and how loud they arrive. Echoes follow the moving targets without repeating that gain increase on every pass.

## Building & Testing

```bash
cd products/resolvent

# Engine-only loop (core, engine, cn-render, DSP and picture-truth tests)
cmake --preset engine -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build --preset engine
ctest --preset engine --output-on-failure

# Full plug-in build (VST3, AU, CLAP, Standalone, editor scripts, plug-in tests)
cmake --preset dev -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build --preset dev
ctest --preset dev --output-on-failure

# Regenerate the factory bank, then check every preset's macros
python3 tools/generate_presets.py
python3 tools/assign_macros.py --check
```

## License

`PolyForm-Noncommercial-1.0.0`
