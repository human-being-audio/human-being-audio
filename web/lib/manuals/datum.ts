// Datum's manual: its pages and every parameter, as products/datum's code makes them
// (core/include/dt/params.h and kick.h, engine/src, ui/src, plugin/src).
import type { ProductManual } from "../manuals.ts";

const manual: ProductManual = {
  intro: [
    "Datum is a kick drum synthesizer. Each hit is a pitched core swept down to its tune, an impact on top (a beater, an FM knock, noise or a sample of your own), and a shaper and envelope that set how it sits in the mix, with four kit slots to play as one kit.",
    "It is made to sit with a bass. Tune it to the track’s key, and if the bass comes into Datum’s sidechain, Sub-Link shows how far apart the two are in pitch and phase and lines them up in one click each.",
  ],
  quickStart: [
    "Insert Datum on an instrument track. MIDI notes 36 to 39 (C2 to D#2) strike the four kit slots, A to D. Or click Strike on the stage, or press a pad on the Play page: higher on a pad strikes harder.",
    "Open the library from the preset name, or right-click the name and pick one of the seven sounds under Start from. Mutate nudges eight parameters for a variation, as one undo step.",
    "Tune it first. Set Tune on the Play page to the track’s key. With a bass on the sidechain, click Tune to root in Sub-Link.",
    "Set how it sits in the groove with Length and Tight, then the click and drive.",
    "Drag the stage’s WAV corner onto a track to get the hit as audio. Or open Compose, play a pattern, and drag out its MIDI or a loop.",
  ],
  layout: [
    "The window is the studio’s: the top bar, the stage, the deck of pages and the macro bar. The stage draws the hit as frequency over time, measured from the engine’s own render under the lines its formulas draw. Sub-Link is on its right. Along its bottom are the stations, in the order a kick is made: Play, Core, Impact, Shape, Master and Compose. Click a station to open its page in the deck. The source strip there holds Env 1, Env 2, LFO, Velocity, Note and Random, and the matrix. Datum opens at 1280 × 800, or smaller where the screen needs it (80 % on a 1366 × 768 laptop); the size at the top bar’s right end opens a menu from 70 % to 200 %, and the session keeps the size.",
    "With no routes, velocity changes only a hit’s level. The default routes add more: Velocity lowers Force, Beater tone and Noise tone for softer hits, so a soft hit is struck more gently, not just played quieter. A full-velocity hit plays the values as set.",
  ],
  pages: [
    {
      title: "Play",
      body: [
        "The voicing column sets how notes play. VOICE is the choke: Mono chokes every ringing hit over 1.2 ms; Split Sub fades only the older hits’ sub; Poly 4 has no choke and plays up to four hits, stealing the oldest. KEYS is Kit, where notes 36 to 39 play slots A to D and other notes play the nearest slot, or Chromatic, where every note plays the active slot transposed by its distance from note 36. QUALITY oversamples the shaper 4×, 8× or 16×. ON RENDER sets the step a bounce or export plays at when your host renders offline: As live, or a step above the one you play at. Your session keeps it, presets and A/B leave it as it is, and a host that renders in real time plays the live step. A note-off is ignored: a kick plays its whole length.",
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
        "Load sample takes a .wav, .aif, .aiff or .flac, or drop the file on the editor. The sample is summed to mono, normalised and kept with the session, and loading it raises Sample to 65% if it was below 5%. Align moves the sample so its peak lands on the core’s first peak, flipping its polarity if that lines them up better. Clear removes it.",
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
        "Drag MIDI out for the pattern as a clip (960 PPQ, notes 36 to 39), or Loop WAV for it as audio. Bounces, like the stage’s WAV, render at 16× as 32-bit float stereo WAVs in Music/Human Being Audio/Datum/Bounces.",
      ],
      sections: ["Compose"],
    },
    {
      title: "Sub-Link",
      body: [
        "Sub-Link compares the kick with the bass on Datum’s sidechain: “In phase, kick and bass add; against each other, they cancel.” Turn on Datum’s Sidechain input in your host (it is off by default) and send the bass to it. The panel then reads the bass’s root (found between 30 and 140 Hz), the kick’s pitch and its distance from that root, and the phase between the two.",
        "Tune to root sets Tune to the nearest octave of the bass’s root within 28 to 120 Hz. Match phase sets Start phase so the kick meets the bass in phase. Both work only while sidechain audio is coming in, and each is one undo step.",
      ],
    },
    {
      title: "Modulators and the matrix",
      body: [
        "Env 1 and Env 2 are drawn curves that play once from each hit over their time, with the curve editor and shape strip. The LFO has a tempo rate from 8 bars to 1/32 (or Hz in the Free modes), four modes and a shape; drawing on it switches its shape to Custom. Each has a depth.",
        "The matrix holds sixteen routes. Its sources are Env 1, Env 2, the LFO, Velocity, Note, Random (drawn once per hit) and the eight macros; its destinations are Datum’s continuous values, grouped as Core, Impact, Shape and Master.",
      ],
      sections: ["Env 1", "Env 2", "LFO"],
    },
  ],
  parameters: {
    "macro{n}":
      "A macro: moves whatever the matrix routes it to. The first eight host parameters, so a controller’s first bank holds them.",
    tuneHz:
      "The pitch the sweep ends on, shown with its note. Each kit slot’s tune offset moves it, and in Chromatic mode so does the note’s distance from note 36.",
    punchAmt:
      "How far above Tune the pitch sweep starts, scaled by Pitch depth.",
    lengthMs: "The hit’s length before Tight, the slot’s length and Zero-X.",
    clickAmt:
      "The impact layer’s level: the beater, FM knock, noise and sample together.",
    drive: "How hard the body drives the shaper.",
    tight:
      "Shortens the hit (by up to 42%) and deepens the box cut (by up to 2.5 dB).",
    force:
      "How hard the kick is struck. It scales the pitch sweep, the Twin-T’s strike and the impact. 100% is a full-velocity hit; the default Velocity route lowers it for softer ones.",
    coreTopology:
      "The core: Sine, Twin-T (a struck resonator with a diode drive), Harmonic (partials H2 to H6) or Membrane (drum-head modes).",
    startPhase:
      "Where the core’s cycle starts. Match phase in Sub-Link sets it. Starting off a zero crossing gets a 0.15 ms rise, so it does not click.",
    "harm{n}":
      "The level of one of the Harmonic core’s partials, at that multiple of the fundamental.",
    harmTilt: "How much faster the higher partials decay than the lower ones.",
    tension:
      "How far the pitch rises with level: strongly on Membrane, slightly on the other cores.",
    cavityHz: "The cavity resonator’s tuning.",
    cavityQ:
      "The cavity resonator’s resonance and mix into the body. Off below 1%.",
    pitchDepth: "The range of the pitch sweep, which Punch moves through.",
    beaterType:
      "The beater: Felt, Wood, Plastic, Leather (with some noise), Metal, or Dirac (a single sine cycle).",
    beaterHard: "The beater’s hardness: harder is shorter.",
    beaterTone:
      "The beater’s low-pass at a full-velocity hit. The default Velocity route lowers it, by up to an octave for the softest hits.",
    fmDepth:
      "The level and depth of the FM knock: a two-operator click riding the pitch.",
    fmRatio: "The FM knock’s modulator frequency against its carrier.",
    fmDecayMs: "How long the FM knock takes to fall 60 dB.",
    noiseMode: "The noise burst’s filter: low-pass, band-pass or high-pass.",
    noiseLevel: "The noise burst’s level.",
    noiseHz:
      "The noise filter’s frequency at a full-velocity hit; the default Velocity route lowers it at softer ones.",
    noiseQ: "The noise filter’s resonance.",
    noiseDecayMs: "How long the noise takes to fall 60 dB.",
    clickWavMix: "The loaded sample’s level in the impact.",
    subLevel: "The sub band’s level.",
    bodyLevel: "The body band’s level.",
    clickLevel: "The click band’s level.",
    envAttack: "Lifts or cuts the attack region, by up to 6.5 dB.",
    envPunch: "Lifts or cuts the body region around 24 ms, by up to 5.5 dB.",
    envTail: "Lifts or cuts the tail from about 58 ms on, by up to 7 dB.",
    shaperType: "Which of the twelve shapers drives the body.",
    shaperGlue:
      "How much of the sub goes through the shaper with the body; the rest bypasses it, delay-matched.",
    boxCutHz: "The centre of the box cut.",
    boxCutDb: "The box cut’s depth; Tight adds up to 2.5 dB to it.",
    boxZeroPhase:
      "On, the box cut turns each partial down as it passes, with no phase shift; off, it is a minimum-phase cut.",
    airWidth:
      "Spreads the noise’s right channel away from its left. The sub stays mono.",
    phaseRotate: "Rotates the whole kick’s phase. Bypassed at 0°.",
    disperseAmt:
      "How much of the disperser’s all-pass chain mixes in with the dry kick.",
    disperseHz: "Where the disperser works.",
    outputDb: "The output level.",
    ceilingDb: "The highest sample peak Limit lets out.",
    limitOn:
      "Soft-clips at the ceiling with no look-ahead and no latency. Off, a safety clip at about +1.2 dBFS stays.",
    humanize:
      "Varies each hit’s pitch by up to ±0.4% and its length by up to ±3%. At 0 every hit is identical.",
    activeSlot:
      "The kit slot the editor edits, Chromatic mode plays and the pads strike.",
    slotMorph:
      "Blends each hit’s slot settings (tune, length, click, drive and level) toward the next slot’s: A toward B, and D round to A.",
    seqRun: "Runs the Compose pattern.",
    seqSteps: "The pattern’s length in steps.",
    seqRate: "The pattern’s step length.",
    seqSwing:
      "Delays every second step of the pattern, by up to half a step at 50%.",
    keyTrack:
      "Kit: notes 36 to 39 play slots A to D. Chromatic: every note plays the active slot, transposed.",
    chokeMode:
      "Mono chokes every ringing hit; Split Sub fades only the older hits’ sub; Poly 4 plays up to four hits without choking.",
    zeroCross:
      "Moves the hit’s end (by at most 15 ms) so the tail closes on a zero crossing.",
    headroomMode:
      "The Harmonic core’s partials’ starting phases: Zero, Schroeder or Peak-Min.",
    quality: "The shaper’s oversampling. Presets do not change it.",
    refBassMode:
      "A reference sub-bass that plays under the pattern while it or the host plays. Not saved in presets or undo.",
    "env{n}Time":
      "How long the envelope takes to play its curve once from the hit.",
    "env{n}Depth":
      "How far the envelope moves what it is routed to; negative turns it upside down.",
    lfoRate:
      "The LFO’s cycle in bars and note values, in the Sync and Retrig modes.",
    lfoHz: "The LFO’s rate in the Free modes.",
    lfoMode:
      "Sync follows the host; Retrig restarts on each hit; Free runs on its own clock; Free R restarts it on each hit.",
    lfoShape:
      "The LFO’s wave. Custom plays the drawn curve, and Drift is a smooth random walk.",
    lfoPhase: "Where the LFO’s cycle starts.",
    lfoDepth:
      "How far the LFO moves what it is routed to; negative turns it upside down.",
  },
};

export default manual;
