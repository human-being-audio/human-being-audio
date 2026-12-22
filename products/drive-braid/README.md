# Drive Braid

Drive Braid is a three-band distortion effect in development at Human Being Audio. Let the bass roughen the top of a sound while keeping the middle intact.

## Play

For a sine, start with **Sine Bloom** after HBA-3X12’s **Sine Driver**. Play a low note. Press **Low** at the foot of the arches to isolate it. Raise **Brass**, move the first split across the note and listen for changes in the upper harmonics. Press **Low** again to hear the full mix. Try **Underwire** to keep a clean bass while folding what sits above it. For a different take on that same sine, compare **Octave Ink**, **Ripsaw** and **Piston** with the transport running.

Drag either frequency tag or the ring below it on the main display. The frequency tags mark the settings at rest. The curves and smaller moving dots follow modulation. The Low, Mid and High buttons switch solos independently of the arch levels.

Start with **Carbon Arc** on a moving bass or **Glass Elevator** on chords. Raise Drive and use Compensate to take back a proportion of that gain. Pull the ring at the top of an arch up to hear those bands distort together. Each ribbon opens with the peak of that pair before its level control. The most recent reading is on the left, with one reading per visible frame. **Listen** lets you audition each band or just the extra distortion that a pair or Trio makes. These taps are before return gains and Mix, so a link remains audible in isolation even when its level in the mix is zero.

- **Monitor** changes what you hear when Listen is on Mix. Choose **Links** to hear every pair and the Trio together at their actual levels with Spread applied. **Delta** subtracts the phase-aligned dry signal from the current mix, including gain differences. Both follow Mix and pass through the output and limiter. Try **Cross Talk** on a busy bass line. The individual bands are clean, so Links and Delta isolate the same changes. A solo takes priority. Choose **Normal** to hear the full result. The project remembers Monitor, and loading a preset resets it.
- Try the **SEQ** presets on sustained material with the host running. **Switchyard** moves the points of a custom transfer in time. **Relay Race** trades distortion between pairs. **Skip Glass** pulses the mid and high returns. All nine patterns respond to incoming audio without MIDI.
- **Links** draws the four contributions for a fixed three-tone test at the inputs of the three bands. They share a vertical scale. Grey traces show each interaction at full strength and coloured traces show its contribution at the current level. Drag the dots across the rows or type a percentage. Spread scales the side signal in these interactions alone.
- **Bands** gives each band a pad. Drag across for Feed or up for Wet. Each pad compares a −12 dB sine with its shaped blend at the band’s solo tap before Return. The readout is the peak of that test signal. The graph rescales to fit both signals. Drag the splits on the main graph or type the frequencies on the right. Feed drives a band and every interaction it participates in. Wet blends each distorted band with its phase-aligned clean signal. At zero Wet the clean return bypasses Drive, Feed and compensation. Its driven signal still goes into the links. Return sets the level of the blend.
- The five **Curve** buttons above the arches choose a common transfer and open the editor. **Classic** blends tanh with a rounded clip. **Five Cell** folds the signal repeatedly. **Uneven** has a lower ceiling on the negative half, while **Rectify** turns that half upwards. The two left handles change Fold and Bias. Drag the right handle left to increase Drive.
- **Draw** keeps a separate editable shape. **Trace into Draw** replaces it with 16 samples of the selected law from −1 to +1 before compensation, limited to that vertical range. The ends hold beyond that range. Pencil fills in skipped points during a stroke. Points lets you drag one point or right-click it for modulation. Mirror copies one side to the other with opposite sign. The central zero stays fixed. A stroke or a whole edit takes one Undo.
- The 32 bars on Curve show what happens to a −12 dBFS peak sine through Drive and the selected shape alone, before compensation. Hover for individual harmonic levels, down to −72 dB. This static test leaves out the crossover, band feeds, links and final output stage.
- **Follow** lets the input or a sidechain move a link. For example, drag Env onto Low + Mid and choose a negative depth to keep the low end clean on loud hits.
- **Output** sets the wet input, dry/wet Mix, stereo output, peak ceiling and Quality. The studio's shared limiter has lookahead. The Mix control blends the sum of the actual crossover bands with the distorted sound so both share the crossover phase. Host bypass uses the latency-matched input.
- **Motion** opens four tempo-aware modulators. Each of 32 matrix slots can carry a response curve and a second source to scale its depth. The first eight of 60 automatable parameters are performance macros.

## Signal path

Both channels use the shared LR4 three-band crossover at 2×, 4× or 8×. For a common zero-preserving shaper F and low, middle and high inputs L, M, H the Low + High stem is `F(L + H) − F(L) − F(H)`. Trio is `F(L + M + H)` less the sum of the three single-band signals and three pair stems. With the band returns at unity, all three Wet controls at 100% and Spread at zero, all four links at 100% reproduce the single shaper on the summed feeds. Pull them to zero for three independent shapers. The **All In** and **Split Current** presets explore these extremes with different voicings.

Draw reduces aliasing where the signal crosses a corner. On each oversample it estimates the signed slope of each driven band, adds those slopes for each combination and averages the current curve over a centred triangular window of that radius. The same straight line passes through unchanged. The curve has no added delay relative to the clean signal. The editor shows the static transfer. Faster sweeps round its corners more than slow ones.

The seven-way calculation lives in [circuit.h](core/include/xd/circuit.h). All stems share the same oversampling phase. Listen changes crossfade before downsampling and the stereo DC blockers. The limiter and stereo output protection are last.

## Build and verify

```sh
cd products/drive-braid
cmake --preset dev -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build --preset dev
ctest --preset dev
build/dev/tools/xd-render --preset presets/carbon-arc.json --out /tmp/carbon-arc.wav --source bass
build/dev/tools/xd-render --preset presets/salt-mirror.json --in input.wav --out /tmp/salt-mirror.wav
python3 tools/assign_macros.py --check
```

The renderer accepts mono or stereo WAV at the file’s rate (PCM16, PCM24 or float32, 22.05 kHz and above). Add `--dry-out /tmp/dry.wav` to capture the original audio alongside the processed result.

The engine preset runs the DSP, preset and parameter tests without JUCE. The dev preset adds the formats, editor harness and host tests. See the shared [studio guide](../../AGENTS.md) and [parameter reference](docs/parameters.json).
