# Timeslip

Multiband elastic and tape time-shaper, coupled fader gate, stereo time-slip and 12-slot live performance effect (`VST3`, `AU`, `CLAP`, `Standalone`) in development at Human Being Audio.

Draw time-offset and volume-gate trajectories directly on a beat-locked stage while playing twelve live slots from the stage pads, host automation or MIDI (`C3`–`B3` when MIDI Notes is enabled).

## Follow a link across pages

Open **Links** or pick a trace. The top row shows what moves what, and by how much. In **Ghost Cymbals**, choose **Bright** to see it move **Tone · Cutoff**. The destination menu lists every link from that source. Choose **Show Tone** to jump to the control. Drag the signed percentage to change its depth, or open its menu to invert or remove the link. **Curve** opens that link’s response. **Sources** brings back the row of source shortcuts.

For a second destination, drag **Tape Bright** from the top row, pause over **Time** until it opens and drop on **Swing**. You can also choose **+ Link** on any page. The first destination stays connected. On a narrow screen use **+** to add a destination, the destination menu for **Edit response** and **Done** to bring back **Edit** and **MIDI**.

## Play the recording as modulation

Load **Ghost Cymbals** and play a drum loop for two bars. The audio runs forward. In **Traces**, switch **Head** between Live and Pad 4. On Pad 4, the filter opens to the brightness of cymbals read backwards. Choose **Trace pads** and slide across the stage pads to play just the control head. The amber marker shows the read position within the visible cycle. Leaving Traces returns the pads to normal. MIDI still plays the audio. You can also right-click a pad and choose **Read traces from this pad**. All six sources also work in the matrix's Via column.

- **Tape** reads at the left playback head, following the middle band when split. **Live** follows incoming audio. **Pad 1–12** reads the chosen Time curve at full depth on a separate, silent head. Its own length overrides the playing cycle. Changing this control never launches a pad.
- **Delay** in beats moves all six reads back into the recording. Negative values move towards live input and stop there. **Glide** smooths the result after the read. Both take modulation. In **Receding Ink**, the recorded level moves the reader itself.
- **Level** follows stereo power from −60 to 0 dBFS. **Bright** measures the high-frequency share above a 2 kHz crossover. **Tone** rises on a repeating waveform and falls on noise.
- **Pitch** tracks a single dominant note around A3 (220 Hz). At full routing to Pitch, the range is two octaves each way. The first pitch reading takes a few tens of milliseconds. Chords can give ambiguous notes. **Shadow Singer** uses Tone as Via to soften those movements.
- **Pan** follows energy balance from left to right. **Width** measures the share of side energy. Mono gives zero, a hard pan gives half and opposite polarity gives full width. Try **Split Seam** on a stereo break.
- Choose one, two or four beats. **Hold view** keeps all six drawings while live routes continue. **Print to M1–M4** replaces that lane’s shape with an editable loop, detaches it from a leader and resets its clock. The depth and existing routes stay in place. One Undo restores the previous lane. You can print several parts of the same gesture by returning to Traces before you resume the view. Only the printed curves travel with the session.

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

Shape edits travel with a saved preset or session. For recordable switches, put the shapes on different pads, then automate **Slot** and **Splice Slot**. All eight continuous Splice controls take Motion, macro and performance sources through the matrix. The 81 factory programs keep the first 73 in order and add eight in Traces.

With the pads focused, use the arrows to select a pad. Hold Return to play it in Hold mode and release to let go. Shift+Return opens its menu.

The editable points stay on the selected pad while the bright line follows the playing pad. The speed profile shows the unswung curve. The live marker accounts for Swing. The bright line shows the requested path before tape inertia or gate smoothing, with fine lines dividing its travel into eighths. In three-band mode amber is low, green is mid and blue is high. The blue window marks the middle band. The upper and lower bars are the input and output peaks for each part of the cycle, using the louder channel and capped at full scale.

## Open the filter before a reversed snare

Loop a break, load **Return Fire** and click **Hit** in the source strip. On **Gate → Tape Hit**, drag the left point towards the centre for a shorter rise. Take it all the way to the centre and the filter waits for the snare. Drag the right point out to let the brightness linger. **Sustain** lengthens both sides.

Timeslip marks sharp changes on either input channel as it records. The left tape head plays those marks in either direction, even with the gate shut. With **Multiband** on it follows the middle band. The marks describe the tape path, so a jump over a hit can skip it. A held head lets the previous pulse die away.

- **Hit Lead** sets up to 300 ms of rise at the current head speed. The attack has to be on the tape already. A short delay shortens the rise. There is no advance at the live edge.
- **Hit Tail** takes 12 ms to 1.2 seconds to fall to zero. Record the two endpoints separately in the host. Double-click either point to reset it.
- **Fader** shows the pulses in green behind the purple gate. Drag **Hit** onto a destination, or choose **Tape Hit** as a matrix source or **via**. The live input envelope and the attack currently under the tape head can be on different beats.

In **Heel Print**, the returning hit opens the gate and restores treble while the low band stays on the grid. **Glass Throat** raises the resonances on each attack. **Pinwheel** lets the hits decide how much Motion 1 reaches the filter.

## Keep the bite of a slowed hit

Load **Silver Lining** on a drum loop and open **Tone → Air Return**. Pull down to hear just the half-speed tape, then drag up to bring back the top of the same hit at its recorded pitch. Drag left to include more of the stick or right to leave just the hiss. **Air Edge** is the lower edge of this layer, from 1 to 16 kHz.

Air Return reads short, overlapping pieces at the tape head, even in reverse. It goes through the same fader gate as the dragged sound. With **Multiband** on it reads the high band only. **Transient Keep** does a different job. It brings through an attack from the live input, even when the tape is playing something older.

- The blue line shows how much detail you asked for. The bright line shows what the speed allows through now. A normal-speed or faster head adds nothing. At half speed or slower the whole setting is available.
- **Brake** (Brk) in the source strip follows that slowdown even with Air Return at zero. Use it to lower the filter cutoff or scale another route. It follows playback speed in either direction, uses grain pitch for Sync Pitch and Formant, and blends the two readings on a Freeze Grain hold. With two heads it follows the stronger slowdown. In a split it watches High.
- Try **Brake Dust** for a stop with a steady low band, **Paper Choir** for a pitched voice, or **Reverse Stitch** for backwards playback with Drive under the window.

## Move pitch and body separately

Start with **True Fifth** on a voice or chord. Open **Time → Pitch**. Drag across to move the grain pitch in semitones, up to raise the resonances or down to lower them. Set **Pitch** and **Body Shift** by number for finer tuning. The blue trail holds up to four seconds of the two settings after modulation. **Speed** returns to the tape profile.

In **Formant**, set Body Shift to zero to keep the resonances near their original frequencies as the notes move. The dotted diagonal shows where the resonances follow the transposition, including any pitch stored on the playing pad. In the other modes Body Shift moves the colour of the warped signal. **Tape** gets its pitch from the slope, and **Freeze Grain** uses the Pitch control on a hold.

- **Little Giant** drops the pitch an octave while lifting the resonances. **Hollow Reed** uses Brake to bring them down.
- In **Twin Orbit**, two Motion lanes sweep pitch and body a quarter cycle apart. Raise **Radius** to widen the path. Record either axis, or route **Window** to Body Shift to change the colour of just one part of a bar.

The engine measures the spectral envelope of the warped sound in up to 24 Bark bands. Both channels share the same correction and level matching. The correction changes the balance of the harmonics that are there. It cannot recreate missing harmonics. On a sudden change of note, a fast stereo level check keeps the previous correction from boosting the new attack too far. At zero Body Shift outside Formant, the correction sleeps after a short fade.

## Playback quality and timing

**Quality** changes the width of the speed-dependent tape reader and the oversampling of Drive and Filter. A faster pass filters out input frequencies that would fold back into the track. Pitched grains line up using both channels unless Flutter or Stereo Slip separates the heads. Pitch drops can bring in up to eight overlapping grains to cover short attacks. Near the live edge, Sync Pitch and Formant shorten the grains when a pitch change would push a hit late. A short extra read catches a fresh attack between grain launches. On held chords, the heads check for a repeating section on both channels before reaching further back. The check spans several grains so a quiet dip between two close bass notes in mono can pass without losing either note. On a note with vibrato the reader compares the length of individual cycles. When the note bends, it follows the nearby waveform to keep the rate of the vibrato closer to the original. Grain Size still sets the full window away from the live edge. Extreme bends and dense chords can still waver.

At 48 kHz, Timeslip reports 139, 147 or 151 samples of latency at 2×, 4× or 8×. The default 4× adds about 3.06 ms in total, including the limiter delay. Dry, wet and bypass keep the same delay when Limit switches. Full-band and split tapes run together so a change of split can fade over 3 ms without dropping the previous beat.

## Core capabilities

- **Causal time-offset engine.** Every point on the time curve sets a beat-locked delay offset into a continuous stereo ring buffer, turning slopes into exact varispeed playback (`+1×` horizontal, `+0.5×` half-time, `0×` freeze, `-1×` reverse, `+2×` double-time) and downward jumps into beat repeats with automatic dual-head equal-power de-click crossfading (`0.5–40 ms`).
- **Four read physics modes.** Switch between `Tape` (windowed-sinc varispeed with physical platter inertia and optional capstan flutter), `Sync Pitch` (adaptive overlapping grains with `-24` to `+24 st` independent pitch shift), `Formant` (spectral envelope correction for chords and vocals), and `Freeze Grain` (automatic micro-grain sustain whenever platter velocity approaches a stop).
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
