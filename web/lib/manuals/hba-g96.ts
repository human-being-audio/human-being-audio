// HBA-G96's manual: its 2D Voronoi terrain stage, five deck pages, Motion modulators, and every parameter,
// matching products/hba-g96/core/include/ts/params.h, engine/src, ui/src, and plugin/src.
import type { ProductManual } from "../manuals.ts";
import { MICROTUNING, MPE_PLAY, ON_RENDER } from "./kit.ts";

const manual: ProductManual = {
  intro: [
    "HBA-G96 is a 2D Voronoi timbre-terrain granular and extrema-locked polyphonic synthesizer. Drop any audio file or choose one of six built-in soundscapes to tessellate it into 96 Lloyd-relaxed convex Voronoi facets arranged by spectral brightness, texture, pitch register, or timeline.",
    "Twelve polyphonic voices each run up to eight extrema-locked grains in Silk, Cloud, or Prism mode with YIN fundamental pitch-locking and rate-aware WSOLA phase continuation, feeding 23 studio filter models, ADAA2 warmth, a lowest-note 24 dB/oct mono sub anchor, and an 8×8 Kronecker Halo.",
  ],
  quickStart: [
    "Load HBA-G96 on a MIDI instrument track. A new instance opens on Init (Glass Choir in Silk mode).",
    "Play from a keyboard or MPE controller and drag on the 2D Voronoi terrain to move the sound. To audition with the mouse, click TOUCH: a press on the terrain then plays the cells under it (Shift-click TOUCH or scroll over it for Note, 5th, Min9 or Maj7; right-click it for its menu). Click HOLD to latch a note hands-free while you sculpt, whether TOUCH is on or not.",
    "Use the scroll wheel over the terrain to adjust Grain Size and Shift + wheel to widen or tighten the Spatial Radius. Right-click any facet to lock Freeze on that cell.",
    "Switch between Timbre, Pitch, and Time projections at the top of the terrain, or drop any audio file onto the window to auto-trim silence and tessellate it immediately.",
    "Drag directly on the Grain Prism (X = Grain Size, Y = Smoothness, wheel = Density) or the 2D Sculpt pad (Cutoff × Warmth; wheel for Mono Sub Anchor), and drag WAV ↗ straight onto your DAW timeline to bounce a stereo stem.",
    "Open the library to browse 100 factory presets. Each has eight named macros and at least eight free matrix slots. Try Macro 1 first. Hold a low note on Dockside Fog Horn and turn Bellow, or play a chord on Choir of Satellites and move Ascend through a fifth to an octave.",
    "In Sound Systems, After Hours, Toy Box and Cathedrals, turn Macro 4 to bring in a second Motion lane. Open the matrix and look for Macro 4 in the via column of the Mod 2 route.",
  ],
  examples: [
    {
      title: "Freeze the Reese and keep the filter rolling",
      preset: "Neuro Voronoi Reese",
      setup:
        "Under a two-bar drum loop, hold MIDI note 29 for four bars. Use the first half to establish a repeatable filter rhythm and the second to let the grain source move underneath it.",
      steps: [
        "In TERRAIN turn on Sync Orbit to Tempo. Choose 1 Bar for ORBIT BARS and keep Figure-8. Leave the wheel down so it adds no resonance.",
        "Turn on Freeze Active Cell. New grains now come from the cell under the main cursor. Open the matrix and find Orbit X feeding Cutoff. The horizontal part of the orbit keeps sweeping the Stagger 5 filter once per bar.",
        "With Freeze still on, take ORBIT DEPTH from 34% to 0% and back. The sweep should vanish and return. Settle at 45% for the take.",
        "Automate Freeze off at bar three. Keep Silk and the preset’s 14% RADIUS so each new grain takes the nearest cell as the orbit moves.",
      ],
      listen:
        "Solo the long note across bar three. If a change of cell pulls attention away from the groove, reduce ORBIT DEPTH to 25% and raise the Orbit X route from +34% to +60% to recover most of the filter sweep.",
      controls: [
        "orbitSync",
        "orbitBars",
        "freeze",
        "orbitDepth",
        "filterCutoff",
      ],
    },
    {
      title: "Keep the chord attack and reverse its tail",
      preset: "Garage Tine Organ",
      setup:
        "Make a two-bar answer to a chopped vocal. Play MIDI notes 56, 60, 63 and 67 together on the offbeat after beat two. Hold for one beat. Repeat in bar two at the same velocity.",
      steps: [
        "Set HALO MIX to 0% to expose the Tape Keys grains. Leave ORBIT on Still so both chords start on the same cell. Keep PITCH LOCK at 100% to follow the chord tones.",
        "On GRAIN change MODE from Silk to Prism. Keep ATTACK SNAP at 72%. Prism takes the first grain from the start of the selected cell and plays it forwards even with REVERSE all the way up.",
        "Set SIZE to 120 ms and DENSITY to 3×. Automate REVERSE from 0% in bar one to 100% in the gap before bar two. That flips each new grain after the attack.",
        "Restore HALO MIX to 18% and shorten AMP RELEASE to 90 ms, leaving the end of the bar for the next syllable.",
      ],
      listen:
        "Mute the vocal and compare the two attacks dry. If the backward texture arrives too late, shorten SIZE to 75 ms so the next grains enter sooner.",
      controls: [
        "grainMode",
        "attackSnap",
        "grainSizeMs",
        "density",
        "reverseProb",
      ],
    },
  ],
  layout: [
    "The top bar holds HBA-G96’s Voronoi mark (click for About), the preset selector and library toggle, CPU load, Mutate and its amount, A/B compare, Undo/Redo, window scale, and stereo peak/gain-reduction meters.",
    "The stage centers on the 2D Voronoi Timbre Terrain on the left (96 beveled glacial facets colored by brightness and energy, animated when switching Timbre, Pitch, or Time maps) above a live waveform timeline strip showing each active grain’s real sample position. Active grains illuminate their source tiles with glowing curved tendrils, orbit comet trail, and voice note badges, while hovering any tile reads out its analyzed pitch and brightness.",
    "To the right of the terrain sit the interactive Grain Prism (zoomed active grain waveform overlaid with its adaptive window, Silk/Cloud/Prism selector, Size × Smoothness drag, and wheel Density) and the 2D Sculpt pad (Cutoff × Warmth over a live 32-band output spectrum, exact 23-model filter curve, and live Mono Sub correlation indicator).",
    "Below the stage sit five station tabs (Terrain, Grain, Filter, Envelopes, Halo) beside the draggable modulation source strip (M1–M4, Env, Orbit X, Orbit Y, Vel, Slide, Aftertouch, Matrix). Drag any source onto a control to create a route, or click a station to open its page in the deck above the eight-macro bar.",
  ],
  pages: [
    {
      title: "Terrain",
      body: [
        "Choose among six built-in monophonic-per-frame studio soundscapes (Glass Choir, Bowed Metal, Tape Keys, Reese Morph, Pluck Harp, Rain & Foley) or User Sample for any dropped recording, up to 16 seconds at 48 kHz (8 at 96 kHz); a longer one is cut there. MAP switches the 2D Voronoi layout between Timbre (Brightness × Texture), Pitch (Register × Brightness), and Time (Timeline × Brightness).",
        "ORBIT steers each voice around the cursor along Still, Circle, Figure-8, Drift, Pendulum, or Spiral paths in free Hz or tempo-synced bar lengths. PITCH LOCK tunes every grain to the played MIDI note using each cell’s YIN fundamental estimate, while CELL LEVEL balances quiet and loud regions across a sample.",
      ],
      sections: ["Terrain"],
    },
    {
      title: "Grain",
      body: [
        "MODE picks the granular engine. Silk stays locked to the cursor’s Voronoi tile with rate-aware mid-overlap WSOLA phase continuation for smooth, artifact-free sustains. Cloud scatters grains across the Spatial Radius using golden-ratio quasirandom placement and wide stereo bloom. Prism anchors the first grain cleanly on a cell’s attack onset before gliding into smooth sustain.",
        "SIZE sets grain length (snapped to integer pitch periods on tonal cells in Silk and Prism), DENSITY sets overlap count with measured stereo coherence loudness compensation, and SMOOTH shapes how each grain fades: a flat top with short fades at 0% (Tukey), an even rise and fall at 50% (Hann) and a narrow bell at 100% (Hann²). At every setting a grain fades in from silence and back to it. SHIMMER pitches selected grains by Octave Up, Fifth, Oct + 5th, Sub Down, or Choir ±12.",
      ],
      sections: ["Grain"],
    },
    {
      title: "Filter and Sub",
      body: [
        "Every voice runs one of the studio’s 23 filter models (Clean SVFs, saturating Ladders and Sallen-Key, Variable-Slope, Vowel, Stagger 5, tuned Combs, and Frequency Shifter), with control labels updating to match the active model and live response curves drawn directly from the engine’s transfer functions over a 32-band output spectrum.",
        "WARMTH applies second-order antiderivative saturation (ADAA2) strictly above the sub crossover. With Mono Sub Lock enabled, a lowest-note phase-locked sub oscillator and 24 dB/oct Linkwitz–Riley split collapse everything below SUB SPLIT to strict mono and scrub stereo sub bleed after saturation and Halo.",
      ],
      sections: ["Filter"],
    },
    {
      title: "Envelopes and Voicing",
      body: [
        `The left column holds the studio’s standard voicing controls: VOICE (Poly, Mono, Legato), PORTAMENTO (Always or Legato), BEND range up to ±48 semitones with per-voice MPE, OCTAVE, and per-voice filter oversampling QUALITY (1×, 2×, 4×). ${ON_RENDER} ${MICROTUNING}`,
        MPE_PLAY,
        "By default, pressure opens the filter and slide moves a finger up or down the terrain. Route Pressure to Terrain X and draw a different path with each note. A route from Slide to Terrain Y or Pressure to Cutoff takes over that gesture, so a negative amount reverses it. Grain length, density and filter routes follow individual fingers too.",
        "The centre holds interactive Amp and Mod ADSR graphs above the live Glide curve. Drag any envelope node directly or dial the compact values on the right.",
      ],
      sections: ["Envelopes", "Voicing"],
    },
    {
      title: "Halo and Output",
      body: [
        "Kronecker Halo feeds the upper band through a norm-preserving 8×8 Kronecker unitary diffusion lattice bounded by a passive energy tank, with independent RT60 Decay, high-frequency Damp, dual-window octave Shimmer, and Mid/Side Width.",
        "Output provides clean gain staging, a soft ceiling safety limiter, Touch Play toggle, and buttons to browse or clear the loaded user audio sample.",
      ],
      sections: ["Halo", "Setup", "Macros"],
    },
    {
      title: "Motion and the Matrix",
      body: [
        "Four Motion lanes (Mod 1 to Mod 4) offer stock waveforms, drawable Bezier curves, tempo-synced or free timing, Follow ratio linking, and a shared shape library.",
        "The 32-slot modulation matrix routes Mod 1–4, Mod Env, Orbit X, Orbit Y, Velocity, Key, Pitch Bend, Mod Wheel, Slide, Aftertouch, and the eight macros to any continuous destination, each with its own response map and optional via scaling source.",
      ],
      sections: ["Motion", "Mod 1", "Mod 2", "Mod 3", "Mod 4"],
    },
  ],
  parameters: {
    "macro{n}":
      "The first eight host parameters so hardware controllers map all eight macros on Bank 1.",
    cursorX: "Primary horizontal cursor on the 2D Voronoi terrain.",
    cursorY: "Primary vertical cursor on the 2D Voronoi terrain.",
    radius:
      "Spatial selection circle around the cursor; Shift + wheel over the terrain adjusts it directly.",
    pitchLock:
      "At 100%, every cell plays locked to the played MIDI note via its analyzed YIN fundamental.",
    smoothness:
      "0% is flat-top Tukey for crisp transients, 50% is exact COLA Hann, and 100% is Hann² liquid silk.",
    subLock:
      "Engages the 24 dB/oct Linkwitz–Riley crossover and post-FX sub high-pass scrub for mono low end.",
    quality:
      "Per-voice filter oversampling; presets, Undo, and A/B leave it untouched.",
    touchPlay:
      "Starts off, so a drag on the terrain moves the sound without adding a note; TOUCH on the stage turns it on.",
    "mod{n}Speed": "Automatable tempo multiplier on each Motion lane.",
  },
};

export default manual;
