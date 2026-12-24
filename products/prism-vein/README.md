# Prism Vein

**Chord resonator and spectral colour effect** for Human Being Audio (`VST3`, `AU`, `CLAP`, `Standalone`).

Prism Vein rings whatever comes in (drums, reeses, growls, pads) in a chord: the one its four slots step through with
the bars, or the one you hold on MIDI. What it colours is mixed back over the dry sound by Color, above a sub that
never leaves mono and phase, with the hits kept dry and the top kept smooth.

## Engines

- **Lattice:** a tuned band-pass resonator (TPT SVF) on every partial of every chord note, up to 16 a note in four
  series (Harmonic, Odd, Bell, Bar), each ringing exactly Decay to −60 dB at 200 Hz, shortened above by Damp.
- **Comb:** a waveguide comb loop on each chord note, tuned to the cent, with Drive saturating inside the loop so the
  ring growls as it sustains.
- **Vocoder:** the input's spectrum (8–40 bands, 80 Hz–16 kHz) sung by a carrier: the chord as saws, pulses or noise,
  or the sidechain; Morph blends towards cross-synthesis.
- **Freeze:** a cloud of what came in, held at Decay's pace and sung back as sines at the chord's exact partials
  (Shimmer adds the octave).

Every engine is aligned to the spectral latency (about 21 ms: 1024 samples at 44.1 and 48 kHz, 2048 at 88.2 and 96,
4096 at 176.4 and 192, plus the grit's oversampler), so switching never moves the sound; **Zero** latency mode drops
the spectral engines' latency (Vocoder and Freeze then fall back to the Lattice).

## Play the 100 factory presets

The first 53 keep their host program numbers. The four new groups follow them in the library. On these 47 sounds
the fourth macro fades in a second Motion pattern. Try it halfway first, then push it further to hear the dry hits
come through between chords. The wheel moves the tone and pressure changes how long the chord rings.

- **Drum Chords** · Send a break into Jungle Carillon. Turn Clapper to shorten the bells to a hard strike.
- **Steel Bass** · Try Iron Throat on a sustained Reese. Snarl moves the vowel as it drives the shaper.
- **Voice Prints** · Play a clipped phrase through Emergency Broadcast. Siren takes the carrier up a fifth at halfway
  and an octave at the top. Try a held MIDI chord to replace the four stored chords.
- **Afterimages** · Hold a chord over Snow Over Soho and turn Flurry to bring out the high octave and speed up the spin.

Each preset has eight named macros and leaves at least four matrix slots free. The original sounds are unchanged
at rest. Check existing automation if you reload a factory preset with revised macro routes.

## Chords, space, voice

- Four chord slots edited on the stage's keyboard or the Chords page grid; **Progression** steps them every half, one,
  two or four bars from the host's bar, or holds one; **MIDI** chords take over while held (Hold latches them).
- **Tuning** Equal, Just or Neuro; Shift (semitones), Octave, Detune and Glide; **Spin** turns each partial around the
  stereo field at Spin Rate; **Vowel** and Talk speak the colour through A, E, I, O and U formants.

## Catch one string with MPE

Put **MPE Bow the Break** on a snare loop and turn on **Chords → MPE In**. Send lower-zone MIDI to the effect.
Channel 1 bends the whole chord (±2 semitones). Channels 2–16 each play a string (±48 semitones, up to twelve
strings). The controller can set the ranges with RPN 0. This session switch stays put when changing presets.

Hold F, C and A♭. Press into C just after a hit, then pull it up to E♭. In Lattice, full pressure stretches that
string's decay towards a minute and closes its input to new hits. Slide up to sweep the emphasis through the first
eight partials or down to leave the fundamental. A quick lift damps the string. Sustain keeps its last gesture.
Member notes take over even during a progression, with fast bend smoothing independent of Glide. MIDI hold keeps
a phrase until the next one begins.

**MPE Copper Tines** uses Comb. Pressure lengthens the loop and slide opens or darkens its damping.
**MPE Vowel Relay** uses the internal vocoder carrier. Pressure brings a voice forward and slide changes its octave
component. A sidechain carrier keeps the external audio's pitch. The tuned noise and Freeze masks follow the
played partials. Sub Lock and Shield stay on the input.

## Mix safety

- **Sub Lock:** an LR4 split; everything below passes untouched and in phase (mono with Sub Mono).
- **Shield:** a dual-RMS transient split (transient + body = input) passes the hits dry.
- **Tame:** a 24-band Bark tame cuts what stands out of its neighbours, hardest near Focus.
- **Level matcher:** holds the coloured signal at the dry level (±24 dB, 0.4 s), so Color changes the colour, not the
  loudness; Grit (oversampled ADAA), Air, Output and a soft ceiling follow.

## Modulation

Four Motion modulators, the input, sidechain and transient levels, velocity, key, wheel, pressure, a Random drawn at
every chord change and eight macros (host parameters 1–8) drive a 32-route matrix, each route with its own response
curve. Every factory preset ships its own eight macros. The host can automate all four Motion lanes directly.

## Editor

The stage shows the output's spectrum as a heat map with every chord note's partials drawn over it as veins, the chord
it pulls toward, and eight stations (Colour, Chords, Space, Vowel, Shield, Sub, Tame, Output) whose pages draw the
engine's own responses with handles that store through the routes; Motion, Matrix, Responses and Library follow.
Drive it off-screen with the harness:

```bash
build/dev/ui/pv-ui-snapshot --script tests/ui/scripts/stage.txt
```

## Build & Test

```bash
cd products/prism-vein
cmake --preset engine -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"   # engine only, fast
cmake --build --preset engine && ctest --preset engine
cmake --preset dev -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"      # plugin, editor and UI scripts
cmake --build --preset dev && ctest --preset dev
build/engine/tools/pv-render --preset presets/13-growl-pit.json --phrase demo --out /tmp/growl.wav
```

## License
PolyForm-Noncommercial-1.0.0.
