// Livecut Redux's manual: its pages and every parameter, as products/livecut-redux's code makes them
// (core/include/lc/params.h and modulation.h, src/engine, src/OutputMixer.h, ui/src).
import type { ProductManual } from "../manuals.ts";

const manual: ProductManual = {
  intro: [
    "Livecut Redux is a live beat slicer. Instead of chopping audio into equal slices, it re-edits whatever plays through it the way a jungle or drum & bass producer re-edits a break: it builds phrases of a few bars out of blocks of cuts, and each block repeats, stutters, rolls or fills according to the cutting procedure you choose. It is a ground-up port of Remy Muller’s Livecut, on Nick Collins’ BBCut algorithms.",
    "It follows your host. Phrases start on bar lines and stay locked through loops, scrubbing and tempo changes, and each phrase is drawn from the Seed and its bar, so a loop cuts the same way every time through. While the host is stopped, the input passes through dry.",
  ],
  quickStart: [
    "Insert Livecut Redux on a track or bus with a drum break and press play in your host. It cuts only while the host plays; stopped, the break passes through dry.",
    "Watch the stage: each block of cuts is a band, each cut a card holding the stretch of input it replays, and the rest of the phrase is drawn fainter as it will cut.",
    "Open the library from the preset name and pick one of the 32 factory presets. Move its eight macros.",
    "Click the Cut station and choose a procedure: CutProc11, WarpCut, SQPusher, Bounce, Rush or Loops. Each page draws the next two phrases as that procedure would cut them; click Cut with … to play it.",
    "On the Phrase page, drag Shortest and Longest along the bar axis to set how long a phrase may be, and click New seed for another set of cuts.",
    "Drag the Last phrase corner on the stage onto a track to get the last whole phrase as a WAV.",
  ],
  layout: [
    "The window is the studio’s: the top bar, the stage, the deck of pages and the macro bar. The stage draws the phrase as it is cut, live. Across the top are the cuts: each block of cuts is a band named for what its procedure chose (Repeat, Stutter, Roll, Fill, Ratchet, Rush, Loop and so on), and each cut is a card as long as it lasts and as tall as its gain. A block’s first cut plays the input as it arrives, in ink; its repeats replay that slice, in Livecut’s light, threaded to the slice they read in the input lane underneath. Point at a cut and it says what it is and what it plays. The playhead is the host’s beat at the sample you hear.",
    "Beyond the blocks the engine has planned, the rest of the phrase is drawn fainter: a forecast by the engine’s own planner, exact while nothing changes. Along the stage’s foot are the eight stations, Phrase, Cut, Shape, Glitch, Impact, Texture, Resonance and Output; click one to open its page. The source strip holds Mod 1, Mod 2, Phrase, Random, Wheel, AT (pressure), Slide and the matrix. Livecut Redux opens at 1280 × 800, or smaller where the screen needs it (80 % on a 1366 × 768 laptop); the size at the top bar’s right end opens a menu from 70 % to 200 %, and the session keeps the size.",
    "With Play set to Held, the stage shows HOLD TO CUT: press and hold the phrase to cut while you hold it. Any MIDI note held, or the Cut parameter automated, does the same. A new Livecut has no routes in its matrix.",
  ],
  pages: [
    {
      title: "Phrase",
      body: [
        "A phrase is a few bars cut in blocks. UNITS A BAR sets the grid the cuts fall on, from 6 to 32 units a bar. PLAY is Always, which cuts whenever the host plays, or Held, which cuts only while Cut is held and lets go on the next beat or bar (LETS GO). Latch keeps it cutting after you let go. New seed picks another seed, so every phrase cuts differently.",
        "The centre draws the next three phrases on one bar axis, as they will cut, with handles for the shortest and longest a phrase may be; each phrase draws its length between the two. Straight keeps every cut on even divisions of the beat, so no procedure plays triplets. Hold the phrase holds the last whole phrase as it was cut and plays it on. Swing and Accent are read at the start of each phrase and each block.",
      ],
      sections: ["Phrase"],
    },
    {
      title: "Cut",
      body: [
        "The Cut page has a page for each procedure, explaining it and drawing its next two phrases as it would cut them. Any of them can switch the procedure that plays with its Cut with … button, which reads Cutting now when that procedure is the one playing. CutProc11 (from BBCut) plays odd-length cuts and repeats them, with a stutter roll near the end of each phrase. WarpCut (BBCut) plays plain slices, or rolls that run even, speed up or slow down by Accel. SQPusher (BBCut) plays quavers and semiquavers as busy as Activity, and a fill in Squarepusher’s style on each phrase’s last bar.",
        "Bounce, new to this port, plays straight hits, triplet bounces against the beat, a ratchet that climbs in semitones to close a phrase, and the odd halftime bar. Rush plays the track as it is, and a roll of its last beats into every bar line, even, rushing or dragging. Loops plays a pass, then loops it, folding into its half, quarter and eighth toward the end. Gate is the share of a regular cut that sounds, and the second gate the share of a stutter’s, roll’s, fill’s or ratchet’s. With the Grain or Tape reader on the Texture page, the reader lays out every cut instead, and the procedure’s values rest.",
      ],
      sections: ["Cut"],
    },
    {
      title: "Shape",
      body: [
        "Each cut draws its gain, pan and pitch at random between the bounds on this page; a block’s first cut keeps its pitch. The centre is a box of pan across and pitch up and down: drag its low and high corners to set the bounds, and the dots are this phrase’s cuts. Fade fades each cut in and out, and Accent makes downbeats and backbeats louder and ghost notes quieter.",
      ],
      sections: ["Shape"],
    },
    {
      title: "Glitch",
      body: [
        "Crusher and Comb are swept across each block, from one setting to another, each drawn at random between the Low and High bounds. The crusher lowers the bits and the sample rate; the comb is a short delay, Feedforward or Feedback, with Feedback setting how much returns. The display draws the comb at both bounds.",
      ],
      sections: ["Glitch"],
    },
    {
      title: "Impact",
      body: [
        "Every cut strikes an envelope: up over Strike and down to −60 dB over Decay. Impact’s three tabs follow it. Filter is a low-pass, band-pass or high-pass, Suction (a band whose edges close in on the cutoff by Squeeze) or Sweep (a high-pass at 30 Hz into a low-pass at the cutoff, whose rolls strike a tuned tail). Envelope moves the cutoff by up to ±6 octaves at the envelope’s peak, and Repeat moves it across a block’s repeats, the full amount by its last. Drag the display’s handle sideways for Cutoff and up and down for Resonance.",
        "Drive is one of six shapes, Drive, Wavefold, Digital Wrap, Rectifier, Soft Bounce and Asym 4:1, anti-aliased, and driven harder by Drive Env at the envelope’s peak and by Drive Repeat across the repeats. Transient lifts or cuts each cut’s attack and sustain. Each tab has its own on switch, mix, and chance: at 100% every cut gets it, and lower some cuts play without it.",
      ],
      sections: ["Impact"],
    },
    {
      title: "Texture",
      body: [
        "A CUT READS ITS SOURCE AS sets the reader: Cut plays each cut as it is; Grain plays it as a cloud of short grains around where it reads, at their own pitches and pans; Tape varispeeds it. On the Tape tab, Cycle makes every cut Cycle long, its speed moving from Start Speed to End Speed along Curve, with Alternate speeds swapping the two on every other cut. Stops lets the track play, brakes it onto the grid over Stop and spins it back up; Stops sets how often, from every four bars at 0 to every beat at 4, and a seed and bar stop the same way every time.",
        "The Shift tab is ring modulation or a frequency shift on the cuts, struck by each cut’s envelope (Shift Env) and moved across a block’s repeats (Shift Repeat), with its own chance and mix.",
      ],
      sections: ["Texture"],
    },
    {
      title: "Resonance",
      body: [
        "The Resonator is four tuned voices the cuts strike: a chord over Root, ringing for Decay, with Excite setting how hard the cuts strike it and Ring Mix its level. On the Voices tab, each voice is an interval over the root, from −12 to +24 semitones, and a level; drag a voice along for its interval and up for its level. ORDER puts the resonator before or after Impact and Shift.",
        "The Spectral tab freezes the spectrum (Freeze) or blurs it over time (Smear). The spectral engine adds the latency of its FFT, which Livecut reports to your host.",
      ],
      sections: ["Resonance"],
    },
    {
      title: "Output",
      body: [
        "Mix blends the cuts with the dry input, and Output trims the level. The Limiter is a safety limiter with no latency: it leaves the sound alone below −1.1 dBFS and keeps it under 0 dBFS. Sub Anchor keeps the dry low end under its frequency mono and steady under the cuts; Off below 40 Hz. The display draws the level in and out with a handle for Output, and the meters show the peaks in and out, the limiting and the latency.",
        "MODE is Live or Studio. Studio adds 500 ms of look-ahead, so a cut can start on the input’s attack (Attack align, above Threshold) or play backwards (Reverse, the chance a cut does). The look-ahead is reported to your host as latency.",
      ],
      sections: ["Output"],
    },
    {
      title: "Modulators and the matrix",
      body: [
        "Mod 1 and Mod 2 are Motion modulators on the host’s bars: Mod 1 a bar’s sine and Mod 2 a four-bar rise in a new Livecut, moving nothing until a route reaches for them. For an effect, the note a modulator restarts from is the phrase: Retrig restarts at every phrase, Envelope plays once from each, and Free R runs in Hz from each.",
        "The matrix holds sixteen routes. Its sources are Mod 1 and 2; Phrase, how far through its phrase a block starts; Random, a level drawn for each phrase from the seed and its bar, so it is the same every pass; the mod wheel, pressure and slide (CC74); and the eight macros. A block of cuts reads its routes once, at its own start, which is why the forecast is exact.",
      ],
      sections: ["Mod 1", "Mod 2"],
    },
  ],
  parameters: {
    "macro{n}":
      "A macro: moves whatever the matrix routes it to. The first eight host parameters, so a controller’s first bank holds them.",
    procedure:
      "The cutting procedure: CutProc11, WarpCut and SQPusher from BBCut, or Bounce, Rush and Loops.",
    grid: "How many units a bar holds: the grid the cuts fall on.",
    play: "Always cuts whenever the host plays; Held cuts only while Cut is held.",
    held: "With Play on Held, cuts while on. Pressing the phrase on the stage or holding a MIDI note does the same. Left out of undo and A/B.",
    latch: "Keeps cutting after Cut is let go.",
    quantize:
      "With Play on Held, whether cutting stops on the next beat or the next bar after you let go.",
    mix: "The cuts against the dry input.",
    output: "The output level, before the limiter.",
    phraseMin: "The shortest a phrase may be, in bars.",
    phraseMax:
      "The longest a phrase may be, in bars. Each phrase draws its length between the two.",
    seed: "The seed every phrase is drawn from, with its bar: the same seed cuts the same way every time through.",
    fade: "Fades each cut in and out.",
    gate: "The share of a regular cut that sounds; the rest is silent.",
    fillGate:
      "The share of a stutter’s, roll’s, fill’s or ratchet’s cuts that sounds.",
    swing:
      "Plays the second sixteenth of each pair late: 50% is straight. Read at each phrase’s start.",
    accent:
      "Louder downbeats and backbeats and quieter ghost notes. Read at the start of each block.",
    stutter:
      "CutProc11: the chance of a stutter roll near the end of a phrase.",
    stutterArea: "CutProc11: how near the phrase’s end a stutter may start.",
    repeatsMin: "CutProc11: the fewest times a block repeats its cut.",
    repeatsMax: "CutProc11: the most times a block repeats its cut.",
    warpSlices:
      "WarpCut: the chance a block is a plain slice rather than a roll.",
    warpEven:
      "WarpCut: the chance a roll runs even rather than speeding up or slowing down.",
    warpRitard:
      "WarpCut: the chance an uneven roll slows down rather than speeds up.",
    warpAccel: "WarpCut: the ratio between one cut of a roll and the next.",
    activity: "SQPusher: how busy the quavers and semiquavers are.",
    bounce: "Bounce: the chance of triplet bounces against the beat.",
    ratchet: "Bounce: the chance a phrase closes with a ratchet.",
    climb: "Bounce: how far the closing ratchet climbs, in semitones.",
    halftime: "Bounce: the chance of a halftime bar.",
    rollBeats: "Rush: how many beats the roll into each bar line takes.",
    rollCurve:
      "Rush: the roll’s shape: 0 is even; one way it rushes, the other it drags.",
    rollPitch: "Rush: how far the roll’s pitch rises (or falls) across it.",
    ampMin: "The lowest gain a cut is drawn at.",
    ampMax: "The highest gain a cut is drawn at.",
    panMin: "The furthest left a cut is drawn.",
    panMax: "The furthest right a cut is drawn.",
    pitchMin:
      "The lowest pitch a cut is drawn at. A block’s first cut keeps its pitch.",
    pitchMax: "The highest pitch a cut is drawn at.",
    loopLength: "Loops: the length of the loop the pass folds into.",
    loopDepth:
      "Loops: how many times the loop folds, into its half, quarter and eighth.",
    filterCutoff: "The Impact filter’s cutoff, shown with its note.",
    filterQ: "The Impact filter’s resonance.",
    driveDb: "How hard the Impact drive is driven.",
    shiftHz: "How far the ring modulation or frequency shift moves the cuts.",
    resonatorMix: "The resonator’s level.",
    freeze: "Holds the spectrum, in the spectral engine.",
    hold: "Holds the last whole phrase as it was cut and plays it on.",
    straight:
      "Keeps every cut on even divisions of the beat: no procedure plays triplets.",
    subAnchor:
      "Keeps the dry low end under this frequency mono and steady under the cuts. Off below 40 Hz.",
    limiter:
      "A safety limiter with no latency: untouched below −1.1 dBFS, always under 0 dBFS.",
    "mod{n}Speed":
      "Reads the modulator’s cycle faster or slower, in musical steps from ÷4 to ×4. The one modulator setting a host can automate.",
    reverse: "In Studio mode, the chance a cut plays backwards.",
    crusher:
      "Turns on the crusher: fewer bits and a lower sample rate, swept across each block.",
    comb: "Turns on the comb: a short delay swept across each block.",
    tapeDensity:
      "With Tape’s Stops: how often the track stops, from every four bars at 0 to every beat at 4.",
    mode: "Live has no look-ahead; Studio adds 500 ms, for Attack align and Reverse, reported to the host as latency.",
    attackAlign: "In Studio mode, starts a cut on the input’s attack.",
    attackThreshold:
      "How sharply the input must rise, in dB, for Attack align to hear an attack: lower hears more.",
    bitsMin: "The fewest bits the crusher draws for a block.",
    bitsMax: "The most bits the crusher draws for a block.",
    rateMin: "The lowest sample rate the crusher draws for a block.",
    rateMax: "The highest sample rate the crusher draws for a block.",
    combType: "Feedforward or Feedback comb.",
    combFeedback: "How much of the comb’s delay returns.",
    delayMin: "The shortest delay the comb draws for a block.",
    delayMax: "The longest delay the comb draws for a block.",
    filterOn: "Turns on the Impact filter.",
    filterType:
      "Low-pass, Band-pass, High-pass, Suction (a band closing in on the cutoff) or Sweep (a high-pass at 30 Hz into a low-pass, with a tuned tail).",
    filterChance:
      "How often the filter plays: at 100% on every cut; lower, some cuts play without it.",
    filterEnv:
      "How far each cut’s envelope moves the cutoff at its peak, in octaves.",
    filterRepeat:
      "How far a block’s repeats move the cutoff, in octaves, the full amount by its last repeat.",
    filterMix: "The filtered sound against the unfiltered.",
    squeeze: "Suction: how far the band’s edges close in on the cutoff.",
    tailLevel: "Sweep: the level of the tuned tail each roll strikes.",
    tailDecay: "Sweep: how long the tail takes to fall 60 dB.",
    driveOn: "Turns on the Impact drive.",
    driveMode:
      "The drive’s shape: Drive, Wavefold, Digital Wrap, Rectifier, Soft Bounce or Asym 4:1.",
    driveChance:
      "How often the drive plays: at 100% on every cut; lower, some cuts play without it.",
    driveEnv: "How much more drive each cut’s envelope adds at its peak.",
    driveRepeat:
      "How much more drive a block’s repeats add, the full amount by its last repeat.",
    driveMix: "The driven sound against the clean.",
    transientOn: "Turns on the transient shaper.",
    transientChance:
      "How often the transient shaper plays: at 100% on every cut; lower, some cuts play without it.",
    transientAttack: "Lifts or cuts each cut’s attack.",
    transientSustain: "Lifts or cuts each cut’s sustain.",
    transientTime: "How quickly the transient shaper responds.",
    transientMix: "The shaped sound against the unshaped.",
    impactAttack: "How long each cut’s envelope takes to rise.",
    impactDecay: "How long each cut’s envelope takes to fall 60 dB.",
    reader:
      "How a cut reads its source: Cut as it is, Grain as a cloud of grains, or Tape at a varying speed. Grain and Tape lay out every cut themselves.",
    grainActivity: "How busy the grains are.",
    grainSize: "Each grain’s length.",
    grainDensity: "How many grains overlap.",
    grainSpread: "How far around where the cut reads the grains are taken.",
    grainPitch: "How far each grain’s pitch is drawn from the cut’s.",
    grainPan: "How far each grain is panned at random.",
    tapeLayout:
      "Cycle varispeeds every cut; Stops lets the track play and brakes it onto the grid.",
    tapeStart: "Cycle: the speed a cut starts at.",
    tapeEnd: "Cycle: the speed a cut ends at.",
    tapeCurve:
      "Cycle: how the speed moves from start to end, Linear or Smooth.",
    tapeCycle: "Cycle: how long each cut is, in beats.",
    tapeAlternate: "Cycle: swaps the start and end speeds on every other cut.",
    tapeStop: "Stops: how long a stop takes to brake.",
    shiftOn: "Turns on the ring modulation or frequency shift.",
    shiftMode: "Ring modulation or frequency shift.",
    shiftChance:
      "How often the shift plays: at 100% on every cut; lower, some cuts play without it.",
    shiftEnv:
      "How much further each cut’s envelope moves the shift at its peak.",
    shiftRepeat:
      "How much further a block’s repeats move the shift, the full amount by its last repeat.",
    shiftMix: "The shifted sound against the unshifted.",
    resonatorOn: "Turns on the resonator’s four tuned voices.",
    resonatorRoot: "The note the resonator’s chord is built on.",
    resonatorDecay: "How long the resonator rings.",
    resonatorExcite: "How hard the cuts strike the resonator.",
    "interval{n}": "One resonator voice’s interval over the root.",
    "weight{n}": "One resonator voice’s level.",
    effectOrder: "The order of the cut effects: Impact, Resonator and Shift.",
    spectral: "Turns on the spectral engine, which adds its FFT’s latency.",
    smear: "Blurs the spectrum over time.",
    spectralMix: "The spectral engine’s sound against the dry.",
    "mod{n}On": "Turns the modulator on.",
    "mod{n}Rate":
      "The modulator’s cycle as a musical length, from 32 bars to 1/32, in the Sync, Retrig and Envelope modes.",
    "mod{n}Phase": "Where the modulator’s cycle starts.",
    "mod{n}Depth": "How far the modulator moves what it is routed to.",
    "mod{n}Shape":
      "The modulator’s wave: Sine, Triangle, Ramp Up, Ramp Down, Square, Steps, Custom (the drawn curve), Drift (a new random level each cycle, eased from one to the next) or ADSR.",
    "mod{n}Mode":
      "Sync follows the host; Retrig restarts at each phrase; Envelope plays once from each phrase’s start; Free runs in Hz; Free R runs in Hz from each phrase’s start.",
    "mod{n}Hz": "The modulator’s rate in the Free modes.",
    "mod{n}Sustain": "In Envelope mode, the point of the shape it stops at.",
    "mod{n}Loop":
      "In Envelope mode, plays the shape from its start to the sustain point and round again.",
    "mod{n}Feel": "Straight, Dotted (×1.5) or Triplet (×2/3) lengths.",
    "mod{n}Swing":
      "Delays every second sixteenth, in Sync and Retrig: 50% is straight and 75% the most.",
  },
  // products/livecut-redux/README.md's Credits and License.
  credits: [
    [
      "Remy Muller (mdsp @ Smartelectronix) wrote the original Livecut (2003–2004), released under the GPL v2 or later.",
    ],
    ["Nick Collins designed the BBCut algorithms Livecut implements."],
    ["Livecut-GUI 0.1, a JUCE 6 fork, exposed every parameter in a GUI."],
    [
      "Sean Dearnaley wrote Livecut Redux, a ground-up rewrite, published by Human Being Audio.",
    ],
    [
      "The editor is set in ",
      { href: "https://rsms.me/inter/", text: "Inter" },
      ".",
    ],
    [
      "Livecut Redux builds on ",
      { href: "https://github.com/juce-framework/JUCE", text: "JUCE" },
      ", which is dual-licensed under the AGPLv3 and a commercial JUCE licence; Livecut Redux uses it under the AGPLv3, so a closed-source build would need a commercial JUCE licence. The VST3 SDK is MIT-licensed.",
    ],
  ],
};

export default manual;
