# Timeslip

Multiband elastic and tape time-shaper, coupled fader gate, stereo time-slip and 12-slot live performance effect (`VST3`, `AU`, `CLAP`, `Standalone`) in development at Human Being Audio.

Draw time-offset and volume-gate trajectories directly on a beat-locked stage while playing twelve live slots from the stage pads, host automation or MIDI (`C3`–`B3` when MIDI Notes is enabled).

## Play a splice

Loop a beat and load **Fourth Floor** in the Splice category. The playing pad runs at half speed. Pad 7 supplies a reverse move near the end of the bar. Open **Splice** and drag horizontally across the graph to move the change through the beat. Pull down to get the original timing back. Drag up slowly in Tape mode to hear the speeds between the two moves.

- **From** chooses the starting pad. You can also right-click a stage pad and choose **Start Pad Scan here**. The playing pad keeps its clock and pitch. Set **Offset** to read a different part of the borrowed curves.
- **Center** and **Width** place the window. It wraps across the downbeat. At full width it covers the whole cycle. **Edge** rounds the transition. A short edge between distant tape positions can produce a fast pitch sweep.
- **Splice Time** and **Splice Gate** borrow independent amounts. The gate still needs **Gate Depth** above zero. With both splice amounts at zero the original curves play alone.
- Enable **Split low, mid and high** and raise **Band Spread** to bring the low band in first and the high band in last. Negative values reverse the order. Try **Snare Migration** to keep the low end steady.

## Play the spaces between pads

Load **Chasing Ghosts** and choose **Splice → Scan**. As Motion 1 moves up and down the stack over two bars, the blue bars on the pads show how much of each curve is in play. Turn **Scout** to reach a different set of pads. The moving tape head takes a path between the two shapes, so a sweep can change pitch even between two flat lines. For a gate-only version try **Pocket Radio**.

- **Pad Scan** counts forward from **From**. With pad 12 as the start, 0.25 borrows 75% of pad 12 and 25% of pad 1. At 12 you are back at the start. For a full turn, record a ramp from 0 to 12. A sudden change takes the shorter path.
- Drag horizontally in the graph to move **Center**. Choose **Time**, **Gate** or **Scan** for the vertical axis. Changing axes leaves the other two lanes alone.
- To open a filter on just the last snare, select **Win** in the source row, route **Window** to cutoff and place the window over the snare. It follows the swung clock before matrix modulation and band spread. It works with both splice amounts at zero. Use it as a **via** source to confine another movement to that part of the cycle.

## Build a set of pads

On **Shapes**, select a pad and a bank. **Time** changes its tape move and name. **Gate** replaces just its fader shape. **Pair** writes both. **Fill 12 pads** offers to put the whole bank on the pads, keeping their pitch offsets and cycle lengths. One Undo restores the previous bank. There are eight banks of twelve shapes in each lane, including the original 24 Time and 12 Gate moves.

Shape edits travel with a saved preset or session. For recordable switches, put the shapes on different pads, then automate **Slot** and **Splice Slot**. All eight continuous Splice controls take Motion, macro and performance sources through the matrix. The 61 factory programs keep the original 49 first, followed by eight Splice and four Pad Scan presets.

With the pads focused, use the arrows to select a pad. Hold Return to play it in Hold mode and release to let go. Shift+Return opens its menu.

The editable points stay on the selected pad while the bright line follows the playing pad. The speed profile shows the unswung curve. The live marker accounts for Swing. The bright line shows the requested path before tape inertia or gate smoothing, with fine lines dividing its travel into eighths. In three-band mode amber is low, green is mid and blue is high. The blue window marks the middle band. The upper and lower bars are the input and output peaks for each part of the cycle, using the louder channel and capped at full scale.

## Core capabilities

- **Causal time-offset engine.** Every point on the time curve sets a beat-locked delay offset into a continuous stereo ring buffer, turning slopes into exact varispeed playback (`+1×` horizontal, `+0.5×` half-time, `0×` freeze, `-1×` reverse, `+2×` double-time) and downward jumps into beat repeats with automatic dual-head equal-power de-click crossfading (`0.5–40 ms`).
- **Four read physics modes.** Switch between `Tape` (windowed-sinc varispeed with physical platter inertia and optional capstan flutter), `Sync Pitch` (dual-grain pitch-independent time-warp with `-24` to `+24 st` independent pitch shift), `Formant` (spectral-tilt-compensated grain playback for chords and vocals), and `Freeze Grain` (automatic micro-grain sustain whenever platter velocity approaches a stop).
- **Phase-coherent 3-band split and stereo slip.** Split audio through a 4th-order Linkwitz-Riley 3-band crossover (`Low`, `Mid`, `High`) with independent per-band Time depth, band speed scaling (`Bypass`, `1/2×`, `1×`, `2×`, `Reverse`), independent per-band Gate depth, `Sub Mono` protection, `Transient Keep` onset punch-through, and bipolar `Stereo Slip` L/R time divergence.
- **Playable 12-slot performance matrix.** Trigger twelve editable Time + Gate slots with `Always`, `Hold`, `Latch`, or `One-Shot` behaviour and independent `Launch` and `Release` quantization (`Instant`, `1/16`, `1/8`, `1/4`, `1/2`, `1 Bar`).
- **Velocity-coupled studio filter, ADAA2 drive and modulation.** Post-warp 23-model studio filter with instantaneous platter-velocity cutoff tracking, ADAA2 saturation, 1 kHz spectral tilt, four Motion modulators, envelope follower, 32-slot matrix with response curves and `via` scaling, and eight patch-specific macros per factory preset.

## Building and testing

```sh
cd products/timeslip
cmake --preset dev -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build --preset dev
ctest --preset dev
```

## Offline render and UI snapshot

```sh
build/dev/tools/tl-render --preset presets/01-midnight-halftime.json --out /tmp/timeslip.wav
build/dev/ui/tl-ui-snapshot --script tests/ui/scripts/stage.txt presets/01-midnight-halftime.json
```

## License

PolyForm-Noncommercial-1.0.0. See [LICENSE](LICENSE).
