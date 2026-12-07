// Pole Field's manual: its pages and every parameter, as products/pole-field's code makes them
// (core/include/pf/params.h and modulation.h, core/src/lattice_eval.cpp, engine/src, ui/src, plugin/src). How the
// filter works is the Field Guide's (/learn/pole-field); this says what each control does.
import type { ProductManual } from "../manuals.ts";

const manual: ProductManual = {
  intro: [
    "Pole Field is a filter effect for bass design and break sculpting. Seven resonant sections, fourteen poles and fourteen zeros in all, change shape together as you move a point through a cube of filter shapes, so a sweep morphs from one character into another. Each of the twelve cubes holds eight shapes at its corners; the Imprint Cube can take the resonances of any sound you give it.",
    "Drive sits before, between or after the sections, so the resonances can be pushed from inside the filter. Sub Lock keeps the low end under a split mono and out of the filter altogether. MIDI can play it too: by default the note you play moves every pole, so the filter follows a bass line. The Interactive DSP Field Guide, linked below, shows how the poles, the cube and the imprint work.",
  ],
  quickStart: [
    "Insert Pole Field on an audio track or bus and play a bass, a break or a pad through it.",
    "Open the library from the preset name and pick one of the 50 factory presets, then move its eight macros.",
    "Drag the puck on the stage’s cube: across and up and down moves Morph X and Y on the slice you are on, and the handle on the cube’s receding edge moves Morph Z through its depth. The response beside it and the poles and zeros on the z-plane move with you.",
    "Drag the response’s handle sideways to move Freq: it sits on the curve at the centre of the poles, and every pole slides with it. Pick another cube from CUBE at the top left.",
    "Open the Drive page from its station and choose a shaper. Then open Sub to set where the low end stays clean and mono.",
    "To make the filter follow a bass line, send MIDI to Pole Field: the default Key route moves every pole with the note you play.",
  ],
  layout: [
    "The window is the studio’s: the top bar, the stage, the deck of pages and the macro bar. The stage holds three pictures, each drawn from the formulas the engine runs. On the left is the cube, with its eight corners named, the slice at the morph’s depth and the puck you drag. In the middle is the response the fourteen poles and zeros make as it plays, for both channels, with the input’s spectrum behind it and, with Sub lock on, a handle for the sub split. On the right is the z-plane those poles and zeros sit on. The line beside CUBE reads the topology, the poles and the routing.",
    "Under the pictures are the seven stations, Morph, Filter, Drive, Sub, Follow, Imprint and Output, each with a live picture of its part; click one to open its page in the deck. The source strip along the top holds Mod 1 to 4, Env, Key, Bend, Wheel, Slide, AT (aftertouch) and the matrix. Pole Field opens at 1280 × 800, or smaller where the screen needs it (80 % on a 1366 × 768 laptop); the size at the top bar’s right end opens a menu from 70 % to 200 %, and the session keeps the size.",
    "A new Pole Field, and every factory preset, carries these routes in the matrix: Mod 1 to Morph X and Mod 2 to Morph Y; Key to Freq at +100%, so the poles move one semitone for each semitone played above or below F1; Bend to Freq, by the bent semitones; the mod wheel to Morph Y; slide (CC74) to Morph X, both ways; and aftertouch to Morph Z and Drive. They are ordinary routes: change or remove them as you would any other.",
  ],
  pages: [
    {
      title: "Morph",
      body: [
        "CUBE picks the cube, and MOTION sets how far the four Motion modulators move what they are routed to. The centre shows the cube’s eight corners as tiles, the front face (Z 0) on the left and the back face (Z 1) on the right. Each tile draws the response that corner alone plays at the current Freq, Resonance and Transform, and reads how much of it is playing now. Click a tile to move the morph to that corner, as one undo step.",
        "Between the corners, every section’s frequency and resonance blend smoothly on a logarithmic scale, so a morph sweeps evenly and stays stable even when it is modulated at audio rate. The values on the right are the morph and the filter’s main values: Morph X, Y and Z, Freq, Resonance, Transform, Spread and Mix.",
      ],
      sections: ["Morph"],
    },
    {
      title: "Filter",
      body: [
        "TOPOLOGY sets how the sections are joined: Serial puts them in a row, Hybrid splits them into two interleaved branches summed together, and Parallel sets them side by side. POLES plays 4, 8, 12 or all 14 poles (two, four, six or seven sections), and switching fades rather than clicks. ROUTING filters both channels (Stereo), or only the mid or only the side, letting the other through untouched.",
        "The display shows the response in Magnitude, with each section drawn faint under the total, or in Phase, for the left channel. Drag its handle, which sits on the curve at the centre of the poles, sideways for Freq: it stays under your hand as every pole slides with it. The level stays even as you change the cube, the corner, the topology or the poles, because Pole Field makes up the gain the filter takes away.",
      ],
      sections: ["Filter"],
    },
    {
      title: "Drive",
      body: [
        "SHAPER picks one of eleven curves: Tube, Clip, Fold, West Fold, Sine, Parabolic, Asym 7:1, Asym 4:1, Digital Wrap, Rectifier and Soft Bounce. DRIVE AT puts the shaper Before the sections, Between them (two shapers inside the chain, so the resonances drive the second) or After them. The shapers run oversampled at the Quality set on the Output page, and are anti-aliased. The TRANSFER display shows the curve as it plays; its handle goes with your hand, up for more Drive and sideways for Asym.",
        "FM moves every section’s frequency at audio rate, by up to 2.2 octaves either way at 100%. FM FROM is what moves it: the Input, the Sidechain (both summed to mono), or Pitch Sine, a sine at F1 moved by Freq, so it follows the played note when Key moves Freq.",
      ],
      sections: ["Drive"],
    },
    {
      title: "Sub Lock",
      body: [
        "With Sub lock on, a crossover splits the input at Sub split. Below it, both channels are summed to mono and passed around the filter and the drive, delayed to stay in time with them; above it, the sound goes through the filter. The two parts add back up flat, and the filtered side is high-passed at the split too, so nothing under the split is left in stereo.",
        "With Sub lock on, the SPLIT display has a handle for Sub split, and the stage’s response has another; with it off they are gone, as the split does nothing then, and Sub split’s value still sets it. FIT turns the sub’s phase against the filtered body, so you can choose where the two meet; its display reads how far the sub leads. Fit is accurate from 20 to 400 Hz.",
      ],
      sections: ["Sub"],
    },
    {
      title: "Follower",
      body: [
        "The envelope follower is the Env source: how loud what comes in is, from 0 to 1, to route to anything that moves. LISTENS TO is the Input (after Input gain) or the Sidechain; with no sidechain connected it listens to the input. Sens sets how hard it hears. Attack and Release are the times it takes to rise and to fall 90% of the way to a new level, and the display draws both against the time since the change, with a handle for each and the level now.",
        "The page also holds Motion, which scales the four Motion modulators’ routes. It does not change the Env routes.",
      ],
      sections: ["Follow"],
    },
    {
      title: "Imprint",
      body: [
        "Imprint finds the resonances of any sound, by 14th-order linear prediction, and puts them on one of the Imprint Cube’s four front corners: A top left, B top right, C bottom left and D bottom right. Drop a WAV, AIFF or FLAC on a corner, or click its LOAD, or click CAPTURE to imprint the last 32,768 samples that came in (0.68 s at 48 kHz). CLEAR gives the corner back its own shape. Each corner shows the response it plays.",
        "Imprints play only on the Imprint Cube: click Use the Imprint Cube to switch to it (on it, the button reads Imprint Cube in use). The back corners stay the cube’s own. Imprints are saved with your session and follow A/B and undo.",
      ],
    },
    {
      title: "Output",
      body: [
        "The voicing column holds what MIDI plays with. GLIDE is how long the Key source takes to move 90% of the way to a new note; the first note glides from F1. QUALITY oversamples the filter and the drive 2×, 4× or 8×. ON RENDER sets the step a bounce or export plays at when your host renders offline: As live, or a step above the one you play at. Your session keeps it, presets and A/B leave it as it is, and a host that renders in real time plays the live step. Pole Field follows the last note held, and when you let go, Key stays on the last note, so a host stopping doesn’t drop the filter.",
        "The levels picture shows the sample peaks in and out of each channel, the gain reduction (down from the ceiling, on the same dB scale) and the latency Pole Field reports to your host. Input sets the level into the filter and the follower. Output sets the level of the filtered sound and the sub; Mix blends that with the dry input, which is delayed to stay in time and is not changed by Input or Output. With Limit on, a look-ahead limiter and then a soft clip hold the peak at the ceiling. With it off, only a soft clip from +6 dBFS stays.",
      ],
      sections: ["Output"],
    },
    {
      title: "Motion modulators",
      body: [
        "Mod 1 to Mod 4 each have a page. On turns the modulator on: Mod 1 and 2 are on in a new Pole Field, a half note and a bar long, and Mod 3 and 4 are off. The shapes are Sine, Triangle, Ramp Up, Ramp Down, Square, Steps, Custom (the drawn curve), Drift and ADSR. MODE is Sync, Retrig, Envelope, Free or Free R. In Envelope mode, Loop to sustain plays the shape from its start to the sustain point and round again while the note is held. FOLLOW locks the modulator to another at RATIO.",
        "Their values are Length (from 32 bars to 1/32), Rate in Hz for the Free modes, Feel, Speed, Phase, Swing, Sustain and Depth. Speed is the one a host can automate. Motion, on the Morph and Follower pages and beside the matrix, scales all four modulators’ routes together. In Retrig and Envelope modes, a modulator restarts on each MIDI note.",
      ],
      sections: ["Mod 1", "Mod 2", "Mod 3", "Mod 4"],
    },
    {
      title: "Matrix and responses",
      body: [
        "The matrix holds 32 routes; a factory preset’s own routes, its expression and its macros take at most 28, leaving you at least four. Its sources are Mod 1 to 4, Env, Key, Bend, Wheel (CC1), Slide (CC74, 0 at 64), Pressure (channel or polyphonic aftertouch) and the eight macros. Its destinations are the continuous values, and each modulator’s phase, depth, rate, sustain and swing. A full Key or Bend route to Freq can move the poles past Freq’s own ±48 semitones, to ±96. Motion sits beside the matrix.",
        "The Responses page bends each route’s source before its amount is applied, as described under Modulation below.",
      ],
      sections: ["Matrix"],
    },
  ],
  parameters: {
    "macro{n}":
      "A macro: moves whatever the matrix routes it to. The first eight host parameters, so a controller’s first bank holds them.",
    morphX:
      "Where the morph stands across the cube, from the left corners to the right. Mod 1 and slide move it by default.",
    morphY:
      "Where the morph stands up the cube, from the bottom corners to the top. Mod 2 and the mod wheel move it by default.",
    morphZ:
      "Where the morph stands through the cube’s depth, from the front corners (0) to the back (100%). Aftertouch moves it by default.",
    freq: "Moves every pole and zero together, in semitones. The default Key route adds the played note’s distance from F1, and Bend the bent semitones.",
    res: "How sharp every section’s resonance is, from broad to ringing, against the cube’s own. Pole Field turns the level down as it rises.",
    transform:
      "Bends each zero’s distance from its pole: positive pushes the zeros further from their poles, negative draws them in, tilting each section’s shape.",
    spread:
      "Shifts alternate sections up in the left channel and down in the right, by up to 5 semitones at 100%, to widen the sound.",
    mix: "The filtered sound against the dry input. The dry part is delayed to stay in time and bypasses Input and Output.",
    cube: "The cube of eight filter shapes the morph moves through. On the Imprint Cube, an imprinted front corner plays its imprint.",
    topology:
      "Serial sets the sections in a row, Hybrid in two interleaved branches summed together, Parallel side by side.",
    stages:
      "How many poles play: 4, 8, 12 or 14 (two, four, six or seven sections). Switching fades rather than clicks.",
    stereoMode:
      "Stereo filters both channels; Mid filters only the mid and Side only the side, letting the other through.",
    drive: "How hard the shaper is driven.",
    asym: "Tilts the shaper so it drives one side of the wave harder than the other.",
    foldType:
      "The shaper’s curve: Tube, Clip, Fold, West Fold, Sine, Parabolic, Asym 7:1, Asym 4:1, Digital Wrap, Rectifier or Soft Bounce.",
    drivePos:
      "Where the shaper sits: Before the sections, Between them (two shapers inside the chain) or After them.",
    fmAmount:
      "Moves every section’s frequency at audio rate by the FM source, up to 2.2 octaves either way at 100%.",
    subLock:
      "Keeps everything under Sub split mono and out of the filter and the drive.",
    subSplit:
      "Where Sub Lock splits the low end from the rest, shown with its note. A full route moves it an octave.",
    fit: "Turns the sub’s phase against the filtered body. Accurate from 20 to 400 Hz.",
    inputGain: "The level into the filter, the drive and the follower.",
    outputGain:
      "The level of the filtered sound and the sub, before Mix and the limiter.",
    limit:
      "On, a look-ahead limiter and a soft clip hold the peak at the ceiling. Off, only a soft clip from +6 dBFS stays.",
    ceiling: "The highest sample peak Limit lets out.",
    motion:
      "How far the four Motion modulators move what they are routed to, all together. It does not scale the other sources.",
    envSens: "How hard the envelope follower hears what comes in.",
    envAttack:
      "How long the follower takes to rise 90% of the way to a louder level.",
    envRelease:
      "How long the follower takes to fall 90% of the way to a quieter level.",
    "mod{n}Speed":
      "Reads the modulator’s cycle faster or slower, in musical steps from ÷4 to ×4. The one modulator setting a host can automate.",
    quality:
      "Oversamples the filter and the drive 2×, 4× or 8×. Higher costs more processing and changes the latency Pole Field reports.",
    glide:
      "How long the Key source takes to move 90% of the way to a new note. The first note glides from F1.",
    fmSource:
      "What drives FM: the Input, the Sidechain (summed to mono), or Pitch Sine, a sine at F1 moved by Freq.",
    envSource:
      "What the follower hears: the Input, after Input gain, or the Sidechain. With no sidechain connected it hears the input.",
    "mod{n}On": "Turns the modulator on.",
    "mod{n}Rate":
      "The modulator’s cycle as a musical length, from 32 bars to 1/32, in the Sync, Retrig and Envelope modes.",
    "mod{n}Phase": "Where the modulator’s cycle starts.",
    "mod{n}Depth": "How far the modulator moves what it is routed to.",
    "mod{n}Shape":
      "The modulator’s wave: Sine, Triangle, Ramp Up, Ramp Down, Square, Steps, Custom (the drawn curve), Drift (a new random level each cycle, eased from one to the next) or ADSR.",
    "mod{n}Follow":
      "Own runs the modulator on its own length; choosing another locks it to that one at Ratio.",
    "mod{n}Ratio": "How fast the modulator runs against the one it follows.",
    "mod{n}Mode":
      "Sync follows the host; Retrig restarts on each note; Envelope plays once from the note and holds at Sustain while it is held; Free runs in Hz; Free R runs in Hz and restarts on each note.",
    "mod{n}Hz": "The modulator’s rate in the Free modes.",
    "mod{n}Sustain":
      "In Envelope mode, the point of the shape it holds at while the note is held.",
    "mod{n}Loop":
      "In Envelope mode, plays the shape from its start to the sustain point and round again while the note is held.",
    "mod{n}Feel": "Straight, Dotted (×1.5) or Triplet (×2/3) lengths.",
    "mod{n}Swing":
      "Delays every second sixteenth, in Sync and Retrig: 50% is straight and 75% the most.",
  },
};

export default manual;
