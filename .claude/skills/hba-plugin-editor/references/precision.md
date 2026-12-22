# The precision bar

The founder, 2026-12-01: "precision and accuracy is very important on the UI and in the DSP, Dan Worrall may
review this in the future". Worrall-style reviews test what a plug-in shows and claims against what it does:
the curve on screen against a measured response, the meter against a known signal, a "before and after" at
matched level, the marketing words against a measurement. Everything an HBA editor draws, prints or claims has
to survive that, and the way to make sure is to measure it in a test, not to reason about it.

## Pictures are the DSP

- **The same topology.** Count the filters the engine runs, at which sample rate each runs (oversampling
  included), in which order, with which compensation. Tract Form's first side picture had one high-pass where
  the engine runs two.
- **The same clamps.** If the engine holds a value inside a range (Tract Form keeps the sub split within
  30–400 Hz), the picture draws the clamped value, and the control's text says so.
- **Bilinear (TPT) filters, exactly.** A TPT/bilinear filter at frequency f is its analogue prototype read at
  `hba::dsp::response::bilinearRatio(f, cutoff, fs)` = tan(πf/fs) / tan(πfc/fs), at the rate it runs. Draw
  that and the picture is the digital response up to Nyquist. An analogue prototype read at f/fc is wrong near
  Nyquist by the warping — small at a 4× rate, not at 1×.
- **Nonlinear stages.** Draw the static transfer from the function the engine calls (the same `evalShaper`, the
  same drive gain, wet mix and makeup). A static curve cannot show ADAA's smoothing or aliasing with Quality
  at 1×; don't draw something that pretends to.
- **Measured pictures** (spectra, scopes, a captured hit) say their scale: dBFS with 0 dB a full-scale sine,
  the window and averaging, the time span.
- **Axes in the values' own units**, log axes with labelled decades; a frequency axis label is the frequency.

## Truth tests hold the pictures

Every picture of linear DSP gets a test that measures the engine's own filter objects — not a copy — with
`hba/dsp/probe.h` and compares them with the function the picture draws:

```cpp
hba::dsp::Lr4Highpass hp;                          // the engine's class, at the engine's rate
const auto c = hba::dsp::butterworth(xover, fs);
const double measured = probe::gainDbAt([&](double x) { return hp.process(c, x); }, hz, fs);
CHECK(measured == Catch::Approx(probe::toDb(drawnGainAt(hz, xover, fs))).margin(0.05));
```

- Sweep the parameter range (low, middle and high cutoffs; resonance at its minimum and maximum) and the
  frequencies the picture shows; a test at one setting proves little.
- Tolerances: 0.05 dB where the picture uses the exact digital formula; state any wider tolerance and why.
  Phase within 1° where a picture draws phase (an all-pass, a sub's alignment).
- The formula the picture draws lives in the product's core so the engine test can call it ("one table, two
  readers"); the engine tests link the engine internals (`<p>_engine_internal`).
- Shapers: drive a slow ramp (or DC steps) through the engine's shaper and compare with the drawn transfer.
- `modules/dsp/tests/ProbeTests.cpp` is the template: an LR4 matches its prototype at the bilinear ratio to
  0.01 dB, 20 Hz–18 kHz, at 48 and 192 kHz.

## DSP that does what its controls say

The first precision review (Tract Form and HBA-2X9, 2026-12-01) found these classes of bug. Check every
engine for each.

- **Constants per sample that depend on the rate.** Leaks, one-pole damping, noise level, sample-and-hold
  rates and delay-buffer lengths are derived from Hz and seconds at the rate the engine actually runs,
  oversampling included. HBA-2X9's noise fell 6 dB at 4×, a triangle leak lost 6.6 dB, and a comb could not
  tune below rate/4088. Test that level and tone hold at every Quality setting and at 44.1–192 kHz.
- **Times are times.** Attack is the time to peak; decay and release the time to −60 dB (or say which). A
  one-pole time constant labelled as a time is a lie: HBA-2X9's release was −27 dB at the time shown.
- **Quality says what runs.** Tract Form capped its oversampling above 88.2 kHz while still saying "8×".
- **No hidden couplings.** A level moves a level. Tract Form's Sub and Ceiling secretly set how hard the growl
  clipped (54 dB of clipping at a −6 dB ceiling), and Limit off also bypassed the clipper.
- **No hard-wired modulation.** Aftertouch, the mod wheel and velocity act through routes the matrix shows,
  or not at all. HBA-2X9's aftertouch moved three destinations nobody could see.
- **Every played value is reported.** A live dot that shows the rest value while a route moves the parameter
  hides the modulation.
- **Big-signal pictures.** A response measured at small signal overstates a ladder's resonance at playing
  level by up to 19 dB. Draw at playing level, or label the picture small-signal. Measure at the engine's real
  rate, not a fixed 96 kHz.
- **Handles sit on their curve.** A cutoff handle sits on the response at the cutoff, not at a formula's guess
  of the peak. A control the selected mode ignores is marked irrelevant (`setRelevant([&ctx] { return /* it plays */; })`: a function, read as it draws; `Model::inPlay`
  says it of every control at once, handles and envelopes included, as Subprint does while a print is open).
- **Reach bars go through the engine's own apply function.** A log destination with a power skew moves in
  octaves: drawing the reach linearly put Tract Form's bars 38–53% wrong.
- **Tables where exactness is cheap.** A response map read at control rate goes through `mapSource`. A
  `MapTable` read per sample fires a hold step one cell early, so evaluate breakpoints exactly in the cells
  that hold them.

## Meters

- Say what it measures: sample peak or true peak (4× oversampled), where in the chain (the last thing before
  the host), and its ballistics (hold, release).
- Red only for a real over. A limiter catching peaks below its ceiling is not an over; gain reduction is its
  own mark, in dB, read from the limiter itself.
- A ceiling called "true peak" is measured as true peak; otherwise it is a sample-peak ceiling and is labelled
  so.

## Values

- The text a control shows is the value the engine uses, after its clamps. Rounding never crosses a boundary
  that matters: −0.04 dB is not "0.0 dB"; a clamped 30 Hz split shows 30 Hz.
- Every unit and special form round-trips format → parse, through the host too (`getValueForText`).
- Snapping lands on exact values: compute a tick from its index (k × step), never by adding steps.
- Live dots show what the engine reports (`kit::Model::played`), never a UI-side recomputation.

## Modulation

- A route's response map is exact where routes are read per block (`hba::dsp::mapSource`). Engines that read
  routes every sample play `hba::dsp::MapTable` (`modules/dsp/include/hba/dsp/curve.h`: 256 steps, evaluating
  every step within half a step of a breakpoint or straying more than `kTolerance = 5.0e-4` from its chord
  exactly, so hold steps and sharp knees match the drawn curve).
- A modulator's time is drawn from the functions the engine plays (`hba/dsp/lane_math.h`: `resolveLaneTime`,
  `laneTimePhase`, `laneSwingWarp`); its grid, timeline and playhead read what the engine reports it played, and
  a truth test runs the engine over a played timeline against them (`motion.md`). Musical lengths are exact
  ratios (a triplet is 2/3, never 0.6667).
- A reach bar is the route's whole sweep through its map (its minimum and maximum), in the destination's own
  scale (octaves for a log parameter).

## Labels and claims

- Quality names the oversampling factor it runs ("4×"). The latency a product reports to the host equals the
  latency of its processing — test it with an impulse.
- No "analog", "zero latency", "true peak", "linear phase" or "bit-perfect" in the UI, README, About page or
  website unless a test measures it.
- Where a feature changes level by design (a saturator, an output stage), compare before and after at matched
  level: offer the makeup, or show the level change.

## Level

- Louder reads as better, so a bank whose presets wander in level misleads. The `hba-preset-macros` audit
  prints the bank's level at rest (compare presets by the loudest 100 ms, not whole-file RMS); measure the
  limiter's gain reduction where the renderer reports it; report both spreads.
- A preset that leans on the limiter for its level (gain reduction on most notes, not on peaks) is turned down
  in the patch, not left to the limiter.

## The precision review

Before a product ships, and for any change to its pictures, meter or values, have an independent reviewer
check each section above with measurements: probe the engine's classes against each picture across the range,
play known signals through the meter, round-trip every unit, grep every claim. Ask for findings with file:line,
what the UI says, what the DSP does, the measured numbers and the smallest fix, real bugs apart from honest
approximations, and a list of what was verified true with its tolerance.
