// Pole Field's manual: its pages and every parameter, as products/pole-field's code makes them
// (core/include/pf/params.h and modulation.h, core/src/lattice_eval.cpp, engine/src, ui/src, plugin/src). How the
// filter works is the Field Guide's (/learn/pole-field); this says what each control does.
import type { ProductManual } from "../manuals.ts";
import { ON_RENDER } from "./kit.ts";

const manual: ProductManual = {
  intro: [
    "Pole Field is a filter effect for bass design and break sculpting. Seven resonant sections, fourteen poles and fourteen zeros in all, change shape together as you move a point through a cube of filter shapes, so a sweep morphs from one character into another. Each of the twelve cubes holds eight shapes at its corners; the Imprint Cube can take the resonances of any sound you give it.",
    "Drive sits before, between or after the sections, so the resonances can be pushed from inside the filter. Sub Lock keeps the low end under a split mono and out of the filter altogether. MIDI can play it too: by default the note you play moves every pole, so the filter follows a bass line. The Interactive DSP Field Guide, linked below, shows how the poles, the cube and the imprint work.",
  ],
  quickStart: [
    "Insert Pole Field on an audio track or bus and play a bass, a break or a pad through it.",
    "Open the library from the preset name to explore 100 factory presets. Try Answering Machine on a bass note and turn Reply to move the vowel. For a pitched drum effect, load Bell Factory, send in MIDI notes and push the wheel to deepen the Motion curve.",
    "Drag the puck on the stage’s cube: across and up and down moves Morph X and Y on the slice you are on, and the handle on the cube’s receding edge moves Morph Z through its depth. The response beside it and the poles and zeros on the z-plane move with you.",
    "Drag the response’s handle sideways to move Freq: it sits on the curve at the centre of the poles, and every pole slides with it. Pick another cube from CUBE at the top left.",
    "Open the Drive page from its station and choose a shaper. Then open Sub to set where the low end stays clean and mono.",
    "To make the filter follow a bass line, send MIDI to Pole Field: the default Key route moves every pole with the note you play.",
  ],
  examples: [
    {
      title: "Make a bass pronounce two vowels",
      preset: "Imprint Talkbox",
      setup:
        "Put Pole Field after a harmonically rich saw bass playing a two-bar phrase. Record yourself singing a steady “ah” and “ee” on the same pitch. Trim each to the sustained vowel and save them as separate WAV files.",
      steps: [
        "On Imprint, load “ah” into A and “ee” into B. The analysis takes the resonances from those recordings. Your bass still supplies the pitch, so try the same shapes on two different bass notes.",
        "Set Motion to 0% to stop the preset’s two sweeps. Set Morph Y and Z to 0% and Spread to 0%. You’re on the top edge of the front face, with just A and B in play.",
        "Hold X at 0% for three beats. In Live draw a fast ramp to 100% over the last eighth, then hold it through the downbeat. Compare that quick change with a whole bar of travel.",
        "Leave Sub Lock on at 115 Hz and add Spread back gradually. Stop when the vowels start to sound different in each ear.",
      ],
      listen:
        "If both ends sound alike, check the two corner plots. Similar peaks call for more distinct vowels. If the plots differ, solo a saw one octave higher to give the peaks more harmonics to catch.",
      controls: ["morphX", "morphY", "morphZ", "motion", "subSplit"],
    },
    {
      title: "Make a ghost break move the filter",
      preset: "Sidechain Pump Jaw",
      setup:
        "Hold a Reese for two bars at 172 BPM. On a separate track, cut a snare into a loud backbeat and two quiet sixteenths. Feed that track to Pole Field’s sidechain. In Live, take it pre-fader and pull the track fader down.",
      steps: [
        "On Follow, check that Sidechain is selected. Change just the ghost pattern. The follower should trace those edits while the held bass keeps playing. A disconnected sidechain makes it follow the bass itself.",
        "Set Attack to 3 ms and Release to 70 ms. A sixteenth here lasts 87 ms. The follower loses 90% of its excursion in 70 ms of silence, leaving room for the next hit to register.",
        "Watch Morph X. Raise Sens until the backbeat pushes X just past halfway and the ghosts land around 30–35%. The preset starts at 20% and its Env route can take X to about 57%. The same envelope pushes Drive, so bright hits also get rougher.",
        "Change Release to 220 ms for the second bar. The ghosts now join into a longer vowel. Print both bars and cut the sustained answer against the first bar’s short accents.",
      ],
      listen:
        "If the quiet hits sound as fierce as the snare, back Sens down 3 dB and compare again. If only the grit betrays the rhythm, halve the Env → Drive amount and listen for the vowel first.",
      controls: ["envSource", "envSens", "envAttack", "envRelease", "morphX"],
    },
  ],
  layout: [
    "The window is the studio’s: the top bar, the stage, the deck of pages and the macro bar. The stage holds three pictures, each drawn from the formulas the engine runs. On the left is the cube, with its eight corners named, the slice at the morph’s depth and the puck you drag. In the middle is the response the fourteen poles and zeros make as it plays, for both channels, with the input’s spectrum behind it and, with Sub lock on, a handle for the sub split. On the right is the z-plane those poles and zeros sit on. The line beside CUBE reads the topology, the poles and the routing.",
    "Under the pictures are the seven stations, Morph, Filter, Drive, Sub, Follow, Imprint and Output, each with a live picture of its part; click one to open its page in the deck. The source strip along the top holds Mod 1 to 4, Env, Key, Bend, Wheel, Slide, AT (aftertouch) and the matrix. Pole Field opens at 1280 × 800, or smaller where the screen needs it (80 % on a 1366 × 768 laptop); the size at the top bar’s right end opens a menu from 70 % to 200 %, and the session keeps the size.",
    "A new Pole Field starts with Mod 1 moving Morph X and Mod 2 moving Morph Y. Key moves Freq at +100%, one semitone for each semitone played above or below F1. Bend moves Freq by the bent interval. The mod wheel moves Morph Y, slide (CC74) moves Morph X in both directions and aftertouch moves Morph Z and Drive. Factory presets can change these routes. Open the matrix to see what moves the current sound.",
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
        "Imprint finds the resonances of any sound, by 14th-order linear prediction, and puts them on one of the Imprint Cube’s four front corners: A top left, B top right, C bottom left and D bottom right. Drop an audio file on a corner, or click its LOAD, or click CAPTURE to imprint the last 32,768 samples that came in (0.68 s at 48 kHz). CLEAR gives the corner back its own shape. Each corner shows the response it plays.",
        "Imprints play only on the Imprint Cube: click Use the Imprint Cube to switch to it (on it, the button reads Imprint Cube in use). The back corners stay the cube’s own. Imprints are saved with your session and follow A/B and undo.",
      ],
    },
    {
      title: "Output",
      body: [
        `The voicing column holds what MIDI plays with. GLIDE is how long the Key source takes to move 90% of the way to a new note; the first note glides from F1. QUALITY oversamples the filter and the drive 2×, 4× or 8×. ${ON_RENDER} Pole Field follows the last note held, and when you let go, Key stays on the last note, so a host stopping doesn’t drop the filter.`,
        "The levels picture shows the sample peaks in and out of each channel, the gain reduction (down from the ceiling, on the same dB scale) and the latency Pole Field reports to your host. Input sets the level into the filter and the follower. Output sets the level of the filtered sound and the sub; Mix blends that with the dry input, which is delayed to stay in time and is not changed by Input or Output. With Limit on, a look-ahead limiter and then a soft clip hold the peak at the ceiling. With it off, only a soft clip from +6 dBFS stays.",
      ],
      sections: ["Output"],
    },
    {
      title: "Motion modulators",
      body: [
        "Mod 1 to Mod 4 each have a page. On turns the modulator on: Mod 1 and 2 are on in a new Pole Field, a half note and a bar long, and Mod 3 and 4 are off. The shapes are Sine, Triangle, Ramp Up, Ramp Down, Square, Steps, Custom (the drawn curve), Drift and ADSR. MODE is Sync, Retrig, Envelope, Free or Free R. In Envelope mode, Loop to sustain plays the shape from its start to the sustain point and round again while the note is held. FOLLOW locks the modulator to another at RATIO.",
        "Their values are Length (from 32 bars to 1/32), Rate in Hz for the Free modes, Feel, Speed, Phase, Swing, Sustain and Depth. Each value can have its own automation lane. Motion, on the Morph and Follower pages and beside the matrix, scales all four modulators’ routes together. In Retrig and Envelope modes, a modulator restarts on each MIDI note.",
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
      "The first eight host parameters, so a controller’s first bank holds them.",
    morphX: "Mod 1 and slide move it by default.",
    morphY: "Mod 2 and the mod wheel move it by default.",
    morphZ: "Aftertouch moves it by default.",
    freq: "A Key route adds the played note’s distance from F1, and the default Bend route the bent semitones.",
    res: "It scales each corner’s own resonance.",
    topology:
      "Serial is the one chain, Hybrid the two interleaved chains, Parallel the band-passes side by side.",
    foldType:
      "Tube, Clip, Fold, West Fold, Sine, Parabolic, Asym 7:1, Asym 4:1, Digital Wrap, Rectifier or Soft Bounce.",
    subSplit: "Shown with its note. A full route moves it an octave.",
    fit: "Accurate from 20 to 400 Hz.",
    limit: "Off, a hard cap at +12 dBFS stays as well.",
    motion: "It does not scale the other sources.",
    "mod{n}Speed": "Multiplies the clock speed of Motion lane {n}.",
    fmSource: "With no sidechain connected, Sidechain hears the input.",
    envSource: "With no sidechain connected, Sidechain hears the input.",
    "mod{n}Shape":
      "Sine, Triangle, Ramp Up, Ramp Down, Square, Steps, Custom (the drawn curve), Drift (a new random level each cycle, eased from one to the next) or ADSR.",
    "mod{n}Mode":
      "Sync follows the host; Retrig restarts on each note; Envelope plays once from the note and holds at Sustain while it is held; Free runs in Hz; Free R runs in Hz and restarts on each note.",
  },
};

export default manual;
