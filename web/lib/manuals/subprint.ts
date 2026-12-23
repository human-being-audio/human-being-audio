// Subprint's manual: its pages and every parameter, as products/subprint's code makes them
// (core/include/ln/params.h, dsp_law.h and modulation.h, core/src/modulation.cpp, engine/src/engine.cpp, ui/src,
// plugin/src).
import type { ProductManual } from "../manuals.ts";
import { MPE_PLAY, ON_RENDER } from "./kit.ts";

const manual: ProductManual = {
  intro: [
    "Subprint is a Reese and bass synthesizer that resamples itself. Its core plays up to seven detuned voices in one of eight engines, then a chain of Filter 1, a drive and Filter 2 sculpts it, over a mono sub locked to the note you play. That live sound is the first generation.",
    "Strata prints a pass of it, one to four bars, inside the plug-in, and plays the print back chromatically beside or through the live chain, as a loop or as grains. Stack the print through the chain again for a third generation and more. Each print keeps the sound it was made from, so you can open any of them, change it, and hear every print after it made again.",
  ],
  quickStart: [
    "Insert Subprint on an instrument track and play a bass line. No keyboard to hand? Hold the note readout at the stage’s top left to hear the Drone Key, or click DRONE to hold it.",
    "Open the library from the preset name and pick one of the 100 factory presets. Try Pirate Signal. Hold a low note and turn Rewind to open the first filter as the second sweeps down. In Ghost Prints, pick Ghost Train and move Haunt to bend the reversed print against the live bass.",
    "Pick an XY world from the tabs above the stage’s canvas, Sculpt, Reese, Strata, Disperse or Abyss, and drag on the canvas. The centre adds nothing; each direction moves that world’s pair of controls, named on the canvas.",
    "Open the Core page from its station, choose an engine, and set Unison and Detune. Then shape it on Filter 1, Drive and Filter 2.",
    "On the Strata card, click PRINT to capture the live sound as a generation, then drag GEN MIX to blend it in. STACK +1 sends the print through the chain again.",
    "Click a print’s tile on the Strata card to open it, turn a control, and listen to the prints after it change. DONE takes you back to the live sound.",
    "Click BOUNCE WAV on the Strata card, and when it reads DRAG WAV, drag the render onto a track.",
  ],
  examples: [
    {
      title: "Answer the live Reese with a reversed octave",
      preset: "Bristol Chest Roller",
      setup:
        "Use a two-bar gap between vocal lines for a bass call and response. Repeat the same syncopated MIDI phrase in both bars. Let the second pass change register above the bass.",
      steps: [
        "At the track tempo, play MIDI 29 on its own. Set Print Length to 2 bars on Strata and click PRINT. Subprint renders a sustained note at that pitch. Wait for the waveform.",
        "Choose Reverse and keep Keytrack on. Set Pitch to +12 st and Loop Span to 50%. The octave doubles the print’s playback speed, so it runs through the selected half more quickly.",
        "Keep Parallel and Hi-Strata. Set Band Split to 650 Hz. This leaves the low part of the live Reese in place while the reversed octave comes through above it.",
        "In Live, automate Gen Mix to 0% for the call and 80% for the answer. Make the rise in the gap before the first answering note.",
      ],
      listen:
        "Solo both bars and compare the lowest note. If the answer loses too much growl, raise Band Split to 950 Hz so more of the live midrange carries through.",
      controls: [
        "printBars",
        "strataDir",
        "strataPitch",
        "strataSplit",
        "genMix",
      ],
    },
    {
      title: "Turn a frozen note into an eighth-note pulse",
      preset: "Glass Freeze",
      setup:
        "The build needs a pulse before the hats come in. Sustain MIDI 31 for four bars at 172 BPM. Use the print that appears when the preset loads and leave the wheel at zero.",
      steps: [
        "On Play set Motion to 0% to stop Mod 2 moving the grain start. Raise Gen Mix to 100% on the stage to hear the print through Re-Sculpt.",
        "Open Grain on Strata. Keep Stretch at 0×, set Spray to 0% and turn on Grain sync. Drag Length until the readout shows 1/16.",
        "Set Overlap to 0.50×. Each grain lasts one sixteenth and the next starts two sixteenths later. That leaves a gap as long as the grain, with the separate sub underneath.",
        "Automate Grain Overlap from 0.50× to 2× in bar four. The gaps close as the grains start closer together. Bring the hats in on the next downbeat.",
      ],
      listen:
        "Mute the hats and count eight upper pulses in bar one. If the pulse gets lost under the sustained low note, lower Window from 50% to 20% for a sharper attack.",
      controls: [
        "motion",
        "grainSync",
        "grainLen",
        "grainOverlap",
        "grainShape",
      ],
    },
  ],
  layout: [
    "The window is the studio’s: the top bar, the stage, the deck of pages and the macro bar. Along the stage’s top are the note readout (hold it to audition), DRONE, the five XY world tabs and the source strip, which holds Mod 1 to 6, Velocity, Note, Wheel, Pressure, Slide, Random and the matrix. On the left is the XY world canvas; on the right, the Strata card. Along the foot are the eight stations, in the order the sound flows: Play, Core, Filter 1, Drive, Filter 2, Strata, Sub and Space. Click one to open its page in the deck.",
    "Subprint opens at 1280 × 800, or smaller where the screen needs it (80 % on a 1366 × 768 laptop); the size at the top bar’s right end opens a menu from 70 % to 200 %, and the session keeps the size. Some values show on more than one page, so each page holds what you need for its part of the sound: Drive and Sub Split sit on Filter 1’s page too, and Width on Core, Filter 2 and Space.",
    "A new Subprint, and its eight default macros, carry routes in the matrix: Mod 1 moves Filter 1’s cutoff and Mod 2 Filter 2’s; the mod wheel opens Filter 2 and Core Tone; pressure pushes Drive; slide moves Filter 1. Mod 3 and Mod 4 have routes to Core Tone and Strata Pos but start switched off. Change or remove any of them as you would your own.",
  ],
  pages: [
    {
      title: "The stage: XY worlds and the Strata card",
      body: [
        "The XY world is a pad that offsets other controls from where they are set. At the centre it adds nothing; each direction adds or takes away. Sculpt sweeps Filter 1 (and Filter 2 with it) across and adds drive and Filter 1 resonance up. Reese moves Core Tone and Detune across, and Filter 2, its resonance and Width up. Strata moves Strata Pos across and Gen Mix up, shortening the loop span (or, in Freeze, the grains) as it rises. Disperse sweeps Filter 1 across and adds Disperse and Density up. Abyss moves Sub Warmth and Sub Phase across and closes Filter 1 as it rises. A press on the pad moves the notes you play and adds none of its own; turn on Touch play (on the Play page) and a press with no key down plays the last note played, or the Drone Key.",
        "The Strata card shows the current print as a waveform with its loop window; drag across the waveform to move Strata Pos, and drag the GEN MIX bar to blend the print in. PRINT renders the live sound, Print Length long, as a new first print (and raises Gen Mix to 78% if it was below 5%). STACK +1 sends the last print back through Filter 1, the drive, Filter 2, Disperse and Density for the generation after, up to 32 prints. BACK takes the last print off and CLEAR removes them all; Undo brings either back. LOAD AUDIO takes an audio file of your own, finds its pitch, and plays it as the print. BOUNCE WAV renders Print Length of what Subprint plays now; when it reads DRAG WAV, drag the file onto a track.",
        "Under the waveform each print has a tile, in the order the sound runs through them, with LIVE at the end. Click a tile to open that print: the pages, the matrix, Motion and the macros now show the sound it was made from, and changing them makes that print and every one after it again while the live sound stays as it is. Controls the open print cannot hear are dimmed; they belong to the live sound and still move it. The first print hears the oscillators, and every later one the print before it through the chain. SOLO plays the open print alone and DONE, LIVE or a second click on the tile closes it. A chain of more than five prints shows four at a time, with ‹ and › to reach the rest. Audio you load, and prints from sessions saved before 2.3, play and stack but do not open. Opening a print is not an undo step; each change you make in one is.",
      ],
      sections: ["XY World"],
    },
    {
      title: "Play",
      body: [
        `The voicing column sets how notes play. VOICE is Mono, Legato (overlapping notes tie) or Poly 4, which plays up to four voices of the core and Strata, with the sub following the lowest note. PORTAMENTO is Always or Legato, and the glide graph shows how the pitch arrives over Glide. BEND sets the pitch wheel’s range, OCTAVE shifts the instrument from −2 to +1 octaves, and QUALITY oversamples the core and the sculpting chain 2×, 4× or 8×. ${ON_RENDER}`,
        MPE_PLAY,
        "In Poly 4, hold a fifth on Poly Strata Choir. Press into the lower note to scrub its print, then slide the upper note to open its filter. Try Grain Choir Poly for a sharper response. Pressure brings out drive and resonance. In the matrix, pressure and slide can move each voice’s Tone, Detune, Strata Position, Filter 1 cutoff and resonance, Drive and Output. Drive pushes the individual core before the shared drive stage. Filter 2 and the mono sub stay shared.",
        "AMP is the amplitude envelope, Attack, Decay, Sustain and Release, and Velocity sets how much quieter a soft note plays. Motion scales the six modulators. DRONE KEY is the note the stage’s readout, Drone hold and, with Touch play on, the pad play when no MIDI note is held, from C1 to B1; Drone hold keeps it sounding. Touch play starts off, so the pad only shapes what a keyboard or a clip plays.",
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
        "The drive is a shaper between the filters; it turns its level down as Drive rises, so pushing it changes the tone more than the loudness. Its curves are Tube, Fold, West Fold, Sine, Clip, Parabolic, Asym Soft, Asym Tube, Wrap, Rectifier and Bounce, anti-aliased; Mid Drive and Metal Fuzz, two overdrive pedal models; and Key Crush, a sample-rate crush that follows the note. Asymmetry drives one side of the wave harder than the other. The display draws the curve.",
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
        "Mod 1 to Mod 6 each have a page. Mod 1 and 2 are on in a new Subprint, a bar and two bars long; Mod 3 to 6 are off. The shapes are Sine, Triangle, Ramp Up, Ramp Down, Square, Steps, Custom (the drawn curve), Drift and ADSR. MODE is Sync, Retrig, Envelope, Free or Free R, and in Envelope mode Loop to sustain plays the shape from its start to the sustain point and round again while the note is held. FOLLOW locks a modulator to another at RATIO.",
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
      "The first eight host parameters, so a controller’s first bank holds them.",
    "filt{n}Hz": "For Filter 1, Keytrack moves it with the note.",
    drive: "It changes the tone more than the loudness.",
    width: "The sub stays mono.",
    padX: "At 50% it adds nothing.",
    padY: "At 50% it adds nothing.",
    driveType: "The eleven shapers are anti-aliased.",
    limit: "It reads true peaks at 4×.",
    printBars: "BOUNCE WAV renders the same length.",
    grainStretch: "At 0 the grains hold still.",
    "mod{n}Shape":
      "Drift moves to a new random level each cycle, eased from one to the next.",
    "mod{n}Follow": "Own runs it on its own length.",
    "mod{n}Mode":
      "Envelope holds at Sustain while the note is held; Free R also restarts on each note.",
  },
};

export default manual;
