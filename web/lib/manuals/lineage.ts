// Lineage's manual: its pages and every parameter, as products/lineage's code makes them
// (core/include/ln/params.h, dsp_law.h and modulation.h, core/src/modulation.cpp, engine/src/engine.cpp, ui/src,
// plugin/src).
import type { ProductManual } from "../manuals.ts";

const manual: ProductManual = {
  intro: [
    "Lineage is a Reese and bass synthesizer that resamples itself. Its core plays up to seven detuned voices in one of eight engines, then a chain of Filter 1, a drive and Filter 2 sculpts it, over a mono sub locked to the note you play. That live sound is the first generation.",
    "Strata prints a pass of it, one to four bars, inside the plug-in, and plays the print back chromatically beside or through the live chain, as a loop or as grains. Stack the print through the chain again for a third generation and more, while every control upstream stays editable.",
  ],
  quickStart: [
    "Insert Lineage on an instrument track and play a bass line. No keyboard to hand? Hold the note readout at the stage’s top left to hear the Drone Key, or click DRONE to hold it.",
    "Open the library from the preset name and pick one of the 40 factory presets. Move its eight macros.",
    "Pick an XY world from the tabs above the stage’s canvas, Sculpt, Reese, Strata, Disperse or Abyss, and drag on the canvas. The centre adds nothing; each direction moves that world’s pair of controls, named on the canvas.",
    "Open the Core page from its station, choose an engine, and set Unison and Detune. Then shape it on Filter 1, Drive and Filter 2.",
    "On the Strata card, click PRINT to capture the live sound as a generation, then drag GEN MIX to blend it in. STACK +1 sends the print through the chain again.",
    "Click BOUNCE WAV on the Strata card, and when it reads DRAG WAV, drag the render onto a track.",
  ],
  layout: [
    "The window is the studio’s: the top bar, the stage, the deck of pages and the macro bar. Along the stage’s top are the note readout (hold it to audition), DRONE, the five XY world tabs and the source strip, which holds Mod 1 to 6, Velocity, Note, Wheel, Pressure, Slide, Random and the matrix. On the left is the XY world canvas; on the right, the Strata card. Along the foot are the eight stations, in the order the sound flows: Play, Core, Filter 1, Drive, Filter 2, Strata, Sub and Space. Click one to open its page in the deck.",
    "Lineage opens at 1280 × 800, or smaller where the screen needs it (80 % on a 1366 × 768 laptop); the size at the top bar’s right end opens a menu from 70 % to 200 %, and the session keeps the size. Some values show on more than one page, so each page holds what you need for its part of the sound: Drive and Sub Split sit on Filter 1’s page too, and Width on Core, Filter 2 and Space.",
    "A new Lineage, and its eight default macros, carry routes in the matrix: Mod 1 moves Filter 1’s cutoff and Mod 2 Filter 2’s; the mod wheel opens Filter 2 and Core Tone; pressure pushes Drive; slide moves Filter 1. Mod 3 and Mod 4 have routes to Core Tone and Strata Pos but start switched off. Change or remove any of them as you would your own.",
  ],
  pages: [
    {
      title: "The stage: XY worlds and the Strata card",
      body: [
        "The XY world is a pad that offsets other controls from where they are set. At the centre it adds nothing; each direction adds or takes away. Sculpt sweeps Filter 1 (and Filter 2 with it) across and adds drive and Filter 1 resonance up. Reese moves Core Tone and Detune across, and Filter 2, its resonance and Width up. Strata moves Strata Pos across and Gen Mix up, shortening the loop span (or, in Freeze, the grains) as it rises. Disperse sweeps Filter 1 across and adds Disperse and Density up. Abyss moves Sub Warmth and Sub Phase across and closes Filter 1 as it rises. While you hold the pad without a key down, Lineage plays the Drone Key.",
        "The Strata card shows the current print as a waveform with its loop window; drag across the waveform to move Strata Pos, and drag the GEN MIX bar to blend the print in. PRINT renders the live sound, Print Length long, as the next generation (and raises Gen Mix to 78% if it was below 5%). STACK +1 sends the current print back through Filter 1, the drive, Filter 2, Disperse and Density for the generation after. BACK steps back a generation and CLEAR removes the print. LOAD WAV takes an audio file of your own, finds its pitch, and plays it as the print. BOUNCE WAV renders Print Length of what Lineage plays now; when it reads DRAG WAV, drag the file onto a track.",
      ],
      sections: ["XY World"],
    },
    {
      title: "Play",
      body: [
        "The voicing column sets how notes play. VOICE is Mono, Legato (overlapping notes tie) or Poly 4, which plays up to four voices of the core and Strata, with the sub following the lowest note. PORTAMENTO is Always or Legato, and the glide graph shows how the pitch arrives over Glide. BEND sets the pitch wheel’s range, OCTAVE shifts the instrument from −2 to +1 octaves, and QUALITY oversamples the core and the sculpting chain 2×, 4× or 8×. ON RENDER sets the step a bounce or export plays at when your host renders offline: As live, or a step above the one you play at. Your session keeps it, presets and A/B leave it as it is, and a host that renders in real time plays the live step.",
        "AMP is the amplitude envelope, Attack, Decay, Sustain and Release, and Velocity sets how much quieter a soft note plays. Motion scales the six modulators. DRONE KEY is the note the stage’s readout, the pad and Drone hold play when no MIDI note is held, from C1 to B1; Drone hold keeps it sounding.",
      ],
      sections: ["Play"],
    },
    {
      title: "Core",
      body: [
        "The core is the first generation’s oscillator: seven voices spread across the stereo field, in one of eight engines. Analog Reese is warm detuned saws; Saw Stack a swarm of phase-staggered saws; Pulse Reese pulse waves over a saw; Soft Sync and Hard Sync synced oscillators over a fundamental saw; TZFM two-operator through-zero FM; Sub Fold a sine and saw through a wavefolder; Formant Grain windowed formant bursts. Core Tone shapes each engine’s colour, and the display draws one voice’s wave as it plays.",
        "Unison brings in the outer voices: the centre three always play, and the outer pairs fade in as Unison rises. Detune sets how far apart they are, scaled by Unison. XY WORLD on this page picks the stage’s world too.",
      ],
      sections: ["Core"],
    },
    {
      title: "Filter 1",
      body: [
        "Filter 1 comes before the drive. Its modes are LP 24 (a four-pole low-pass, flat at zero resonance), Post-P1, VariSlope (a low-pass whose slope Core Tone sets, shown here as SLOPE / TONE), Stagger 5, BP 12, Notch, Formant, Comb and FreqShift. Keytrack moves the cutoff with the note: the cutoff is as set at F1, and at 100% follows the note exactly above and below it.",
        "The display draws the response as it plays, with handles for the cutoff and resonance. Drive and Sub Split sit on this page too.",
      ],
      sections: ["Filter 1"],
    },
    {
      title: "Drive",
      body: [
        "The drive is a shaper between the filters; it turns its level down as Drive rises, so pushing it changes the tone more than the loudness. Its curves are Tube, Fold, West Fold, Sine, Clip, Parabolic, Asym Soft, Asym Tube, Wrap, Rectifier and Bounce, anti-aliased, and Mid Drive and Metal Fuzz, two overdrive pedal models. Asymmetry drives one side of the wave harder than the other. The display draws the curve.",
        "Post Drive and Post Tone shape the Strata print (or, in Re-Sculpt, the sound after the chain): Post Drive drives it through a soft shaper and Post Tone tilts it darker or brighter. Output and Ceiling sit here too.",
      ],
      sections: ["Drive"],
    },
    {
      title: "Filter 2",
      body: [
        "Filter 2 comes after the drive and runs in stereo: Width sets its left and right cutoffs apart. Its modes are Dual Notch, Notch, LP 12, BP 12, Phaser 12 (a twelve-pole phaser) and Peak, a resonant boost around the cutoff. The display draws both channels.",
        "Density, Disperse and Gen Mix sit on this page too, so the end of the sculpting chain is in one place.",
      ],
      sections: ["Filter 2"],
    },
    {
      title: "Strata",
      body: [
        "Strata plays the print. Its direction is Forward, Reverse, Ping-Pong, Scrub (the read point follows Start Pos, so moving it scrubs through the print) or Freeze, which plays it as grains and opens the GRAIN tab. Start Pos and Loop Span set the loop window, and Loop Xfade the crossfade where it wraps. Pitch and Fine Tune transpose the print; with Keytrack on it follows the note you play from the note it was printed at.",
        "ROUTING is Parallel, where the print plays beside the live chain, or Re-Sculpt, where it goes through Filter 1, the drive and Filter 2 itself. CROSSOVER is Full, Hi-Strata (the print only above Band Split, the live sound below) or Lo-Strata (the print only below it, the live sound above). PRINT LENGTH is 1, 2 or 4 bars. The GRAIN tab holds Freeze’s grains: Start Pos, Stretch, Length (in note values with Grain sync on), Overlap, Window, Spray, Reverse and Grain Pan.",
      ],
      sections: ["Strata"],
    },
    {
      title: "Sub",
      body: [
        "The sub is a mono sine locked to the note you play, under everything else. Sub Split is the crossover: below it the sub plays alone and stays mono even at full Width and with a transposed print. Sub Warmth adds its 2nd and 3rd harmonics, so it reads on small speakers, and Sub Phase turns its phase against the rest.",
        "Drone Key, Octave and Drone hold sit here too. The displays draw the sub’s wave and the split.",
      ],
      sections: ["Sub"],
    },
    {
      title: "Space",
      body: [
        "Disperse smears the phase with six all-pass stages placed around Filter 1’s cutoff, without changing the level of any frequency; the display draws the phase of each channel. Density glues three bands together and saturates them gently. Width spreads everything above Sub Split, leaving the sub in the middle.",
        "Output sets the level, and with the limiter on, a 4× true-peak look-ahead limiter holds it under Ceiling. Post Tone sits here too.",
      ],
      sections: ["Space"],
    },
    {
      title: "Modulators",
      body: [
        "Mod 1 to Mod 6 each have a page. Mod 1 and 2 are on in a new Lineage, a bar and two bars long; Mod 3 to 6 are off. The shapes are Sine, Triangle, Ramp Up, Ramp Down, Square, Steps, Custom (the drawn curve), Drift and ADSR. MODE is Sync, Retrig, Envelope, Free or Free R, and in Envelope mode Loop to sustain plays the shape from its start to the sustain point and round again while the note is held. FOLLOW locks a modulator to another at RATIO.",
        "Their values are Length (32 bars to 1/32), Rate in Hz for the Free modes, Feel, Speed, Phase, Swing, Sustain and Depth. None of them is a host parameter a host can automate; a macro or a route moves them. Motion on the Play and Core pages scales all six together.",
      ],
      sections: ["Mod 1", "Mod 2", "Mod 3", "Mod 4", "Mod 5", "Mod 6"],
    },
    {
      title: "Matrix and responses",
      body: [
        "The matrix holds 32 routes. Its sources are Mod 1 to 6, Velocity, Note (0 at C2, MIDI 36), Wheel (CC1), Pressure, Slide (CC74, 0 at 64), Random (a level drawn for each note) and the eight macros. Its destinations are the continuous values, and the modulators’ phase, depth, rate, sustain, speed and swing. Motion sits beside it.",
        "The Responses page bends each route’s source before its amount is applied, as described under Modulation below.",
      ],
      sections: ["Matrix"],
    },
  ],
  parameters: {
    "macro{n}":
      "A macro: moves whatever the matrix routes it to. The first eight host parameters, so a controller’s first bank holds them.",
    "filt{n}Hz":
      "The filter’s cutoff. For Filter 1, Keytrack moves it with the note.",
    filt1Res: "Filter 1’s resonance.",
    filt2Res: "Filter 2’s resonance.",
    drive:
      "How hard the sound drives the shaper between the filters. Its level is turned down as it rises, so it changes the tone more than the loudness.",
    tone: "Shapes the core engine’s colour; with Filter 1 on VariSlope, also sets its slope.",
    genMix:
      "Blends the Strata print against the live sound. Silent until there is a print.",
    subLevel: "The sub’s level.",
    unison:
      "Brings in the core’s outer voices: the centre three always play, the outer pairs fade in as it rises.",
    detune: "How far apart the core’s voices are, in cents, scaled by Unison.",
    subWarmth:
      "Adds the sub’s 2nd and 3rd harmonics, so it reads on small speakers.",
    subSplit: "Where the sub takes over: below it, only the mono sub plays.",
    subPhase: "Turns the sub’s phase against the rest of the sound.",
    asym: "Drives one side of the wave harder than the other.",
    filt1Keytrack:
      "How far Filter 1’s cutoff follows the note: as set at F1, exactly at 100%.",
    motion:
      "How far the six modulators move what they are routed to, all together.",
    strataPos:
      "Where the loop window starts in the print. In Scrub, where the read point is.",
    strataSpan: "How much of the print the loop window holds.",
    strataPitch: "Transposes the print, in semitones.",
    strataFine: "Transposes the print, in cents.",
    strataFade: "The crossfade where the loop wraps.",
    postDrive:
      "Drives the Strata print (or, in Re-Sculpt, the sound after the chain) through a soft shaper.",
    postTone:
      "Tilts the Strata print (or the re-sculpted sound) darker or brighter.",
    strataSplit:
      "Where Hi-Strata and Lo-Strata divide the print from the live sound.",
    disperse:
      "Smears the phase with six all-pass stages around Filter 1’s cutoff, without changing levels.",
    density: "Glues three bands together and saturates them gently.",
    width:
      "Spreads everything above Sub Split, and sets Filter 2’s left and right cutoffs apart. The sub stays mono.",
    glide: "How long a new note takes to glide to its pitch.",
    attack: "The amplitude envelope’s attack.",
    decay: "The amplitude envelope’s decay.",
    sustain: "The amplitude envelope’s sustain level.",
    release: "The amplitude envelope’s release.",
    padX: "The XY world’s across position: 50% adds nothing, either side moves the world’s first pair of controls.",
    padY: "The XY world’s up-and-down position: 50% adds nothing, either side moves the world’s second pair of controls.",
    padProgram:
      "Which controls the XY world moves: Sculpt, Reese, Strata, Disperse or Abyss.",
    coreMode:
      "The core’s engine: Analog Reese, Saw Stack, Pulse Reese, Soft Sync, Hard Sync, TZFM, Sub Fold or Formant Grain.",
    filt1Mode:
      "Filter 1’s type: LP 24, Post-P1, VariSlope, Stagger 5, BP 12, Notch, Formant, Comb or FreqShift.",
    driveType:
      "The drive’s curve: eleven anti-aliased shapers, or Mid Drive and Metal Fuzz, two overdrive pedal models.",
    filt2Mode:
      "Filter 2’s type: Dual Notch, Notch, LP 12, BP 12, Phaser 12 or Peak.",
    outputGain: "The output level.",
    strataDir:
      "How the print plays: Forward, Reverse, Ping-Pong, Scrub or Freeze (as grains).",
    strataBlend:
      "Full blends the whole print; Hi-Strata only above Strata Split; Lo-Strata only below it.",
    strataRoute:
      "Parallel plays the print beside the live chain; Re-Sculpt sends it through Filter 1, the drive and Filter 2.",
    strataKeytrack:
      "Plays the print at the note you play, from the note it was printed at.",
    printBars: "How long PRINT and BOUNCE WAV render: 1, 2 or 4 bars.",
    ampVelocity:
      "How much quieter a soft note plays. At 0, every note plays at full level.",
    limit:
      "Turns on the 4× true-peak look-ahead limiter, which holds the output under Ceiling.",
    ceiling: "The highest peak the limiter lets out.",
    grainLen:
      "In Freeze, each grain’s length. With Grain sync on, a note value at the host’s tempo.",
    grainOverlap: "In Freeze, how many grains overlap.",
    grainStretch:
      "In Freeze, how fast the grains travel through the print: 0 holds still, negative goes backward.",
    grainShape:
      "In Freeze, the grains’ window: a pluck at 0, a smooth sine at 50%, a flat top at 100%.",
    grainSpray: "In Freeze, how far each grain’s start is scattered at random.",
    grainReverse: "In Freeze, the share of grains that play backwards.",
    grainSpread:
      "In Freeze, how far the grains are spread across the stereo field.",
    grainSync:
      "In Freeze, sets grain length in note values at the host’s tempo.",
    padTouch:
      "On while the XY world is held: plays the Drone Key when no MIDI note is held.",
    padHold: "Keeps the Drone Key sounding without MIDI.",
    droneNote:
      "The note the stage’s readout, the XY world and Drone hold play, from C1 to B1.",
    playMode:
      "Mono, Legato (overlapping notes tie) or Poly 4 (up to four voices, the sub on the lowest).",
    glideMode:
      "Always glides from the last note; Legato glides only between tied notes.",
    bendRange: "How far the pitch wheel bends.",
    octave: "Shifts the whole instrument by octaves.",
    quality: "Oversamples the core and the sculpting chain 2×, 4× or 8×.",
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
    "mod{n}Speed":
      "Reads the modulator’s cycle faster or slower, in musical steps from ÷4 to ×4.",
    "mod{n}Swing":
      "Delays every second sixteenth, in Sync and Retrig: 50% is straight and 75% the most.",
  },
};

export default manual;
