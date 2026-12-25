// Kick Stencil's manual: its pages and every parameter, as products/kick-stencil's code makes them
// (core/include/dt/params.h and kick.h, engine/src, ui/src, plugin/src).
import type { ProductManual } from "../manuals.ts";
import { ON_RENDER } from "./kit.ts";

const manual: ProductManual = {
  intro: [
    "Kick Stencil is a kick drum synthesizer. Each hit is a pitched core swept down to its tune, an impact on top (a beater, an FM knock, noise or a sample of your own), and a shaper and envelope that set how it sits in the mix, with four kit slots to play as one kit.",
    "It is made to sit with a bass. Tune it to the track’s key, and if the bass comes into Kick Stencil’s sidechain, Sub-Link shows how far apart the two are in pitch and phase and lines them up in one click each.",
  ],
  quickStart: [
    "Insert Kick Stencil on an instrument track. MIDI notes 36 to 39 (C2 to D#2) strike the four kit slots, A to D. Or click Strike on the stage, or press a pad on the Play page: higher on a pad strikes harder.",
    "Open the library from the preset name, or right-click the name and pick one of the seven sounds under Start from. Mutate nudges eight parameters for a variation, as one undo step.",
    "Tune it first. Set Tune on the Play page to the track’s key. With a bass on the sidechain, click Tune to root in Sub-Link.",
    "Set how it sits in the groove with Length and Tight, then the click and drive.",
    "Drag the stage’s WAV corner onto a track to get the hit as audio. Or open Compose, play a pattern, and drag out its MIDI or a loop.",
  ],
  examples: [
    {
      title: "Give the kick and bass a common downbeat",
      preset: "Scalpel F1",
      setup:
        "A kick sounds big alone and disappears when the bass enters. Loop the first two bars of the drop in Live. Send the bass to Kick Stencil’s sidechain and keep both tracks audible.",
      steps: [
        "Start with MIDI 36 at velocity 127 on beat one. Retrigger a simple bass note at 49 Hz on the same beat, with the oscillator phase reset on each attack.",
        "Keep Humanize at 0% and turn off Reference sub on Compose. Watch Bass root in Sub-Link. Once it reads close to 49 Hz, click Tune to root. The kick now settles on G.",
        "Let the newly tuned kick land again before clicking Match phase. Kick Stencil uses the captured hit and bass to choose a Start phase. Compare with Undo and Redo at the same monitor level.",
        "Restore the bass line and listen through its first pitch change. That phase setting applies to every kick, even where the bass moves.",
      ],
      listen:
        "Mute everything except kick and bass. If the downbeat fills out but the next note loses weight, trim Length from 118 to 95 ms and check the two hits again.",
      controls: ["tuneHz", "startPhase", "humanize", "refBassMode", "lengthMs"],
    },
    {
      title: "Slip a second kick into one sixteenth",
      preset: "Roller Piston",
      setup:
        "At 172 BPM a sixteenth lasts about 87 ms. Put a pickup just ahead of the downbeat in a two-bar MIDI clip. Keep the beater bright enough to hear through the break and give the pickup a much shorter tail.",
      steps: [
        "On Play, keep Kit and Mono. Set Length to 160 ms, Tight to 50% and Morph to 0%. Play MIDI 36 at velocity 112 on each downbeat.",
        "Add MIDI 38 at the same velocity on the last sixteenth of bar two. This calls up slot C. Matching velocities keeps the preset’s Velocity routes from changing the beater tone between hits.",
        "Open Compose and drag slot C’s Tune to 0 st, Length to ×0.50, Click to ×1.00 and Level to ×0.75. Leave slot A alone.",
        "Compare the tails. Tight leaves 79% of Length, so A lasts about 126 ms and C about 63 ms before Zero-X adjusts their endings.",
      ],
      listen:
        "Solo the turn into bar one. If both attacks sound equally accented, reduce C’s Click to ×0.70. Bring back the break and check that the heavier beat is still one.",
      controls: ["keyTrack", "lengthMs", "tight", "slotMorph", "zeroCross"],
    },
  ],
  layout: [
    "The window is the studio’s: the top bar, the stage, the deck of pages and the macro bar. The stage draws the hit as frequency over time, measured from the engine’s own render under the lines its formulas draw. Sub-Link is on its right. Along its bottom are the stations, in the order a kick is made: Play, Core, Impact, Shape, Master and Compose. Click a station to open its page in the deck. The source strip there holds Env 1, Env 2, LFO, Velocity, Note, Random and Wheel, and the matrix. Kick Stencil opens at 1280 × 800, or smaller where the screen needs it (80 % on a 1366 × 768 laptop); the size at the top bar’s right end opens a menu from 70 % to 200 %, and the session keeps the size.",
    "With no routes, velocity changes only a hit’s level. The default routes add more: Velocity lowers Force, Beater tone and Noise tone for softer hits, so a soft hit is struck more gently, not just played quieter. A full-velocity hit plays the values as set.",
  ],
  pages: [
    {
      title: "Play",
      body: [
        `The voicing column sets how notes play. VOICE is the choke: Mono chokes every ringing hit over 1.2 ms; Split Sub fades only the older hits’ sub; Poly 4 has no choke and plays up to four hits, stealing the oldest. KEYS is Kit, where notes 36 to 39 play slots A to D and other notes play the nearest slot, or Chromatic, where every MIDI note plays the active slot transposed by its distance from note 36. The pads, the pattern, Strike and the exports always play a slot at its own tune. QUALITY oversamples the shaper 4×, 8× or 16×. ${ON_RENDER} A note-off is ignored: a kick plays its whole length.`,
        "The four pads strike the slots, from full velocity at the top to a quarter at the bottom. In Kit mode they show each slot’s key. Beside them are the kick’s main values, from Tune to Humanize, and the line “Tune it to the track’s key first; Length and Tight set how it sits in the groove.”",
      ],
      sections: ["Play"],
    },
    {
      title: "Core",
      body: [
        "The core is the kick’s pitched body. Its pitch starts above Tune, by Punch scaled by Pitch depth, and sweeps down to Tune along the pitch curve; Force scales the sweep. Sine is a pure sweep. Twin-T is a struck resonator with a diode drive. Harmonic adds partials H2 to H6 to the fundamental. Membrane adds five drum-head modes above it. Tension makes the pitch rise with level, strongly on Membrane and slightly on the others. Cavity adds a resonator tuned by Cavity tune, and is off below 1%.",
        "SWEEP, PARTIALS and CURVES each show the core from a different side. CURVES edits the pitch and level curves: double-click to add or remove a node, drag a node to move it, drag a segment to bend it, and right-click a node to remove it; right-clicking the first node cycles its shape. Reset pitch and Reset level put them back. Zero-X makes the hit end on a zero crossing, so its tail closes without a click. HEADROOM sets the partials’ starting phases for the Harmonic core.",
      ],
      sections: ["Core"],
    },
    {
      title: "Impact",
      body: [
        "The impact is the transient struck over the core, and Click sets its level. BEATER is the beater: Felt, Wood, Plastic, Leather, Metal or Dirac (a single sine cycle). Hardness shortens it and Beater tone low-passes it, with an FM knock beside it. NOISE adds a filtered noise burst, LP, BP or HP; Air width spreads its right channel away from its left, while the sub stays mono.",
        "Load sample takes an audio file, or drop one on the editor. The sample is summed to mono, normalised and kept with the session, and loading it raises Sample to 65% if it was below 5%. Align moves the sample so its peak lands on the core’s first peak, flipping its polarity if that lines them up better. Clear removes it.",
      ],
      sections: ["Impact"],
    },
    {
      title: "Shape",
      body: [
        "BALANCE sets the three bands that make the kick: Sub, Body and Click band, each up to 125%. Shape attack, body and tail lift or cut the envelope in three overlapping regions: the attack by up to 6.5 dB, the body around 24 ms by 5.5 dB, and the tail from about 58 ms by 7 dB. Tight shortens the hit by up to 42% and deepens the box cut by up to 2.5 dB.",
        "SHAPER drives the body through one of twelve shapers, oversampled at Quality with anti-aliasing. Glue sends some of the sub into the shaper with the body; the rest of the sub bypasses it on a delay-matched path, so it stays clean. BOX CUT takes out the boxy band between 180 and 520 Hz. With Zero-phase box on, it turns down each partial as it passes through the band, with no phase shift; off, it is an ordinary minimum-phase cut.",
      ],
      sections: ["Shape"],
    },
    {
      title: "Master",
      body: [
        "PHASE turns the whole kick’s phase with Phase rotate (bypassed at 0°), and the Disperser smears its phase around Disperser tune. OUTPUT sets the level and the ceiling. Limit holds the peak at the ceiling with a soft clip that has no look-ahead and adds no latency; it limits sample peaks, so peaks between samples can pass. With Limit off, a safety clip at about +1.2 dBFS stays. The page shows the true peak out in dBTP.",
        "Humanize varies each hit’s pitch by up to ±0.4% and its length by up to ±3%. At 0 every hit is identical.",
      ],
      sections: ["Master"],
    },
    {
      title: "Compose",
      body: [
        "Compose is a step pattern for the four slots. Play the pattern runs it. STEPS is 16 or 32, RATE is 1/16, 1/16T or 1/32, and SWING delays every second step, by up to half a step. The grooves 2-step, Half and 4/4 fill the grid, and Clear empties it. On the grid, drag to paint steps, with velocity set by height. Right-click a step to cycle its ratchet from one to three hits, click a slot’s letter to cycle the step through the slots, and double-click to clear. While the host plays, the pattern follows its position; otherwise it runs on its own clock at the host’s tempo.",
        "The slot table sets each slot’s Tune offset (±12 semitones), Length, Click, Drive and Level against the main values. REFERENCE SUB plays a sub-bass line under the pattern so you can judge the kick against one. It plays only while the pattern or the host plays, and it is left out of presets and undo.",
        "Drag MIDI out for the pattern as a clip (960 PPQ, notes 36 to 39), or Loop WAV for it as audio; a hit that rings past the pattern’s end carries on at the file’s start, so the file loops. Bounces, like the stage’s WAV, render at 16× as 32-bit float stereo WAVs in Music/Human Being Audio/Kick Stencil/Bounces.",
      ],
      sections: ["Compose"],
    },
    {
      title: "Sub-Link",
      body: [
        "Sub-Link compares the kick with the bass on Kick Stencil’s sidechain: “In phase, kick and bass add; against each other, they cancel.” Turn on Kick Stencil’s Sidechain input in your host (it is off by default) and send the bass to it. The panel then reads the bass’s root (found between 30 and 140 Hz), the kick’s pitch and its distance from that root, and the phase between the two.",
        "Tune to root sets Tune to the nearest octave of the bass’s root within 28 to 120 Hz. Match phase sets Start phase so the kick meets the bass in phase. Both work only while sidechain audio is coming in, and each is one undo step.",
      ],
    },
    {
      title: "Modulators and the matrix",
      body: [
        "Env 1 and Env 2 are drawn curves that play once from each hit over their time, with the curve editor and shape strip. The LFO has a tempo rate from 8 bars to 1/32 (or Hz in the Free modes), four modes and a shape; drawing on it switches its shape to Custom. Each has a depth.",
        "The matrix holds sixteen routes. Its sources are Env 1, Env 2, the LFO, Velocity, Note, Random (drawn once per hit), Wheel (CC1) and the eight macros; its destinations are Kick Stencil’s continuous values, grouped as Core, Impact, Shape and Master.",
      ],
      sections: ["Env 1", "Env 2", "LFO"],
    },
  ],
  parameters: {
    "macro{n}":
      "The first eight host parameters, so a controller’s first bank holds them.",
    tuneHz: "Shown with its note.",
    coreTopology:
      "In order: Sine, Twin-T, Harmonic (partials H2 to H6) and Membrane.",
    startPhase: "Match phase in Sub-Link sets it.",
    "harm{n}": "Each sits at its multiple of the fundamental.",
    shaperType: "Twelve in all.",
    shaperGlue: "The rest bypasses it, delay-matched.",
    airWidth: "The sub stays mono.",
    humanize: "At 0 every hit is identical.",
    activeSlot: "It is also the slot the editor edits.",
    headroomMode: "In order: Zero, Schroeder and Peak-Min.",
    quality: "Presets do not change it.",
    refBassMode: "Not saved in presets or undo.",
  },
};

export default manual;
