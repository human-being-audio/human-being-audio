// Tract Form's manual: its pages and every parameter, as products/tract-form's code makes them
// (core/include/tf, engine/src, ui/src, plugin/src).
import type { ProductManual } from "../manuals.ts";

const manual: ProductManual = {
  intro: [
    "Tract Form is a monophonic neuro bass synthesizer. One master sine drives everything: two phase-modulated voices make a reese, a vocal tract gives it vowels, a wavefolder and a pitch-tracked filter shape its harmonics, and a sub locked to the master’s phase holds the low end steady whatever the growl above it does.",
    "Every stage follows the note. Cutoffs are set in harmonics, the sculpt bands sit on the harmonics, and the sub split is a multiple of the fundamental, so a patch keeps its character from one note to the next.",
  ],
  quickStart: [
    "Insert Tract Form on an instrument track and play a bass line. It is monophonic: in Legato mode, overlapping notes tie, and releasing a note returns to the one still held.",
    "No keyboard to hand? Hold the stage’s note readout to play F1.",
    "Drag the waveform on the stage: sideways moves Morph between the two vowels, and up and down moves Drive into the fold. Double-click it to reset both.",
    "Click a station on the stage (Play, Voices, Tract, Fold, Filter, Sculpt, Sub or Output) to open its page in the deck below.",
    "Open the library from the preset name. Every factory preset has its own eight macros; move them first.",
    "On the Output page, click Bounce WAV to render four bars of the last note you played. When it is ready, drag the WAV onto a track.",
  ],
  layout: [
    "The window is the studio’s: the top bar, the stage, the deck of pages and the macro bar. The stage holds two periods of the sound, read from a rising zero crossing of the master: the sub in ink, the growl faint and the output lit, with the spectrum under them. The puck on it shows Morph and Drive as set (a ring) and as played (a dot). Along the stage are the eight stations, each with its value line and a small picture; click one to open its page. The source strip is captioned Motion and holds Mod 1 to 6, Vel, Note, Wheel, Press, Slide, Rand and the matrix. A modulator’s chip opens its page, and the others open the matrix.",
    "The macro bar’s right end sums up the voicing and opens the Play page, where it lives. Tract Form opens on the Voices page at 1280 × 800, or smaller where the screen needs it (80 % on a 1366 × 768 laptop); the size at the top bar’s right end opens a menu from 70 % to 200 %, and the session keeps the size.",
  ],
  pages: [
    {
      title: "Play",
      body: [
        "The voicing column: VOICE is Mono, which retriggers every note, or Legato, which ties overlapping notes. PORTAMENTO is Legato, gliding only between tied notes, or Always, gliding from the last note every time. BEND sets the pitch wheel’s range, and an RPN 0 message from your controller can set it too. OCTAVE shifts the instrument from −2 to +1 octaves, and QUALITY oversamples the voices 2×, 4× or 8×. ON RENDER sets the step a bounce or export plays at when your host renders offline: As live, or a step above the one you play at. Your session keeps it, presets and A/B leave it as it is, and a host that renders in real time plays the live step. Glide is linear in pitch, and the glide graph shows how the pitch arrives. Sustain (CC64) holds notes.",
        "AMP is the amplitude envelope, with Velocity setting how much a soft note is quieter. PITCH PUNCH starts each note up to 24 semitones sharp and falls to pitch within Punch time; it is struck harder by harder notes. Beat sets how fast the reese beats, by scaling both voices’ detune. With Beat lock on, the voices beat in time instead: Beat picks a division from 8 bars to 1/32, and the voices sit a constant distance in Hz from each other, so they beat once per division at any note.",
      ],
      sections: ["Play"],
    },
    {
      title: "Voices",
      body: [
        "Two voices, A and B, make the reese. Each is a Sine, Saw, Pulse or PD oscillator, with its own shape, phase, ratio and detune, and each is phase-modulated by the master sine. A PM and B PM set how far, and Coupling scales both, up to 8 radians. Drag a voice’s handle sideways for its phase and up and down for its shape. Changing a model crossfades rather than clicks.",
        "STACK plays up to seven copies of each voice, detuned apart by Spread. Restart the phase on each note starts every note at the same phase, so the attack is the same each time; if the last note is still sounding, it fades out over a millisecond first. The top right shows the beat in cents, or with Beat lock on, its division and rate in Hz.",
      ],
      sections: ["Voices"],
    },
    {
      title: "Tract",
      body: [
        "The tract is a vocal tract: five formant filters, as a voice shapes a vowel. FROM and TO pick two vowels (a, æ, e, i, o and u), and Morph moves between them, keeping the loudness even. Tract mixes it in. Shift moves every formant up or down by up to two octaves, and Q makes them broader or narrower. Drag the FORMANTS display sideways for Shift and up and down for Q, and the VOWELS chart for Morph.",
        "PLACE puts the tract before the fold (Pre), where the fold distorts the vowel, or after it (Post), where the vowel shapes the fold’s harmonics.",
      ],
      sections: ["Tract"],
    },
    {
      title: "Fold",
      body: [
        "The fold is a wavefolder, run at about 768 kHz whatever the host rate, so its harmonics don’t alias back. TYPE picks one of eleven curves. Drive pushes the voices into it, by up to 30 dB, and Asym tilts it so it folds one side more than the other. Warp mixes the folded sound with the clean one. The TRANSFER display shows the curve (drag it for Drive and Asym), and ON A SINE shows what it does to a sine (drag it for Warp).",
        "FEEDBACK feeds the voices back into their own phase modulation, through a delay measured in cycles of the note (a quarter to four), so it stays in tune. Weight tilts the sound darker, by up to 12 dB per octave above a pivot that follows the note.",
      ],
      sections: ["Fold"],
    },
    {
      title: "Filter",
      body: [
        "The filter follows the note: Reach sets its cutoff in harmonics of the fundamental, from the 2nd to the 256th. Clean is a plain 24 dB/octave low-pass with no resonance or drive. Ladder and Sallen-Key (a two-pole, 12 dB low-pass) self-oscillate at high resonance, and Low-pass, Notch and Post-P1 complete the set. Filter drive drives it by up to 24 dB. Drag the RESPONSE display sideways for Reach and up for Resonance.",
        "PLACE puts it before the fold or after it. Before the fold, a clean low-pass at four times Reach still bounds the fold’s output, drawn faint on the display.",
      ],
      sections: ["Filter"],
    },
    {
      title: "Sculpt",
      body: [
        "Sculpt is a bank of up to six bands set on the harmonics, after the filter and Weight. Sculpt places the first band from the 1.5th to the 48th harmonic, and each further band is Spread times higher. Depth cuts them by up to 30 dB or lifts them by up to 15. Resonance narrows them.",
        "Bell is a set of peaks and dips. Phaser makes them all-pass notches with feedback, and Comb tunes a comb filter to the first band; both spread left and right slightly with Width. A dashed REACH line shows where the filter’s cutoff falls among the bands.",
      ],
      sections: ["Sculpt"],
    },
    {
      title: "Sub",
      body: [
        "The sub follows the master sine’s phase, so it never drifts against the growl above it. Sub split sets where the two divide, as a multiple of the note from 1.5 to 6 (kept within 30 to 400 Hz). Below the split, Sub sets the sub’s level and Sub warmth adds its 2nd and 3rd harmonics. Above it, Growl sets the rest. Fit turns the sub’s phase against the growl, so you can choose where they meet.",
        "The SPLIT display has handles for Split, Sub and Growl, and the FIT display for Fit and Warmth.",
      ],
      sections: ["Sub"],
    },
    {
      title: "Output",
      body: [
        "Everything below Mono below (the crossover) is mono. Above it, Mid and Side set the stereo balance, and Width spreads the voices: at 0 the output is exactly mono. Squash is a three-band compressor on the growl that lifts quiet detail and holds peaks; at 0 it leaves the level untouched. The phase scope and correlation show the stereo picture.",
        "Ceiling sets the output’s level, and only ever turns it down. Limit at the ceiling keeps the output at or under it. With Limit off, a soft knee starts at +6 dBFS and a hard cap at +12 dBFS stays. The page reads how much the limiter and the clipper are taking off.",
        "Bounce WAV renders four bars of the last note you played, at 16× oversampling, at the last tempo and the host’s sample rate, with no tail so the file loops. It reads Rendering, then Drag WAV; drag it onto a track. Files are saved as 32-bit float stereo WAVs in Music/Human Being Audio/Tract Form/Resamples, named for the preset, note and tempo.",
      ],
      sections: ["Output"],
    },
    {
      title: "Motion",
      body: [
        "Six modulators, Mod 1 to Mod 6, each with its own page. Each has a shape (Sine, Triangle, Ramp up, Ramp down, Square, Steps, Custom, Drift or ADSR), a mode (Sync, Retrig, Envelope, Free or Free R), a length or rate, Feel, Speed, Phase, Swing and Depth. In Envelope mode it plays once from the note, holds at Sustain and, with Loop to sustain on, repeats up to it. Follow makes a modulator play another’s shape at a ratio; editing a follower edits its leader’s curve. Motion, on the matrix page, scales what every modulator sends.",
        "The matrix holds thirty-two routes. Its sources are the six modulators, Velocity, Note (0 at C2, reaching ±1 three octaves either side), Wheel (CC1), Pressure (channel, poly or MPE), Slide (CC74 or MPE), Random (drawn per note) and the eight macros. Its destinations are Tract Form’s continuous values, grouped as Voices, Tract, Fold, Filter, Sculpt, Sub, Output and Movement; choices, switches and the macros are not destinations. In the default patch, Mod 1 moves the voices’ phases, Mod 2 Morph, Mod 3 Drive and Mod 4 Beat. Routes and macro names are saved with the preset and the session.",
      ],
      sections: [
        "Matrix",
        "Mod 1",
        "Mod 2",
        "Mod 3",
        "Mod 4",
        "Mod 5",
        "Mod 6",
      ],
    },
  ],
  parameters: {
    "macro{n}":
      "A macro: moves whatever the matrix routes it to. The first eight host parameters, so a controller’s first bank holds them.",
    coupling:
      "How hard the master sine phase-modulates both voices; scales A PM and B PM, up to 8 radians.",
    beat: "How fast the reese beats: scales both voices’ detune. With Beat lock on, picks the division instead.",
    reach: "The filter’s cutoff, in harmonics of the note.",
    tract: "How much of the vocal tract is mixed in.",
    warp: "Mixes the folded sound with the clean one.",
    sculpt: "Where the first sculpt band sits, in harmonics of the note.",
    motion: "Scales what all six modulators send.",
    width:
      "Spreads the voices across the stereo field. At 0 the output is exactly mono.",
    glide: "How long the pitch takes to glide to a new note; linear in pitch.",
    phaseReset:
      "Starts every note at the same phase, with a 1 ms fade first if the last note is still sounding.",
    beatLock:
      "Locks the reese’s beat to the tempo: Beat picks a division from 8 bars to 1/32.",
    punchAmt: "How far above the note each note’s pitch starts.",
    punchMs: "How long the pitch punch takes to fall to the note.",
    aDetune: "Voice A’s detune, scaled by Beat.",
    bDetune: "Voice B’s detune, scaled by Beat.",
    aRatio: "Voice A’s frequency as a multiple of the note.",
    bRatio: "Voice B’s frequency as a multiple of the note.",
    aPhase: "Voice A’s phase against the master.",
    bPhase: "Voice B’s phase against the master.",
    aPm: "How far the master phase-modulates voice A, and in which direction; scaled by Coupling.",
    bPm: "How far the master phase-modulates voice B, and in which direction; scaled by Coupling.",
    aModel:
      "Voice A’s oscillator: Sine (a warped sine), Saw, Pulse or PD (phase distortion).",
    bModel:
      "Voice B’s oscillator: Sine (a warped sine), Saw, Pulse or PD (phase distortion).",
    aShape: "Bends voice A’s wave; on Pulse it narrows the pulse.",
    bShape: "Bends voice B’s wave; on Pulse it narrows the pulse.",
    stack: "How many copies of each voice play, spread by Spread.",
    spread: "How far the stacked copies are detuned from each other.",
    fbTime: "The feedback delay, in cycles of the note, so it stays in tune.",
    fbAmount: "How much of the voices feeds back into their phase modulation.",
    vowelA: "The vowel Morph starts from.",
    vowelB: "The vowel Morph moves to.",
    morph: "Moves the tract from vowel A to vowel B.",
    tractShift:
      "Moves every formant up or down. Formants stay within 60 Hz to 18 kHz.",
    tractQ:
      "How broad the formants are: lower is broader, 50% is a natural voice, higher is narrower.",
    tractPos: "Pre puts the tract before the fold; Post after it.",
    foldType: "The fold’s curve.",
    drive: "How hard the voices drive the fold, up to 30 dB.",
    asym: "Tilts the fold so it folds one side more than the other.",
    weight:
      "Tilts the sound darker, up to 12 dB per octave above a pivot that follows the note.",
    filterType:
      "The filter’s model. Clean is a plain 24 dB/octave low-pass with no resonance or drive; Ladder and Sallen-Key (a two-pole, 12 dB low-pass) self-oscillate.",
    filterRes: "The filter’s resonance. Clean has none.",
    filterDrive: "How hard the filter is driven, up to 24 dB. Clean has none.",
    filterPos:
      "Post puts the filter after the fold; Pre before it, with a clean low-pass at four times Reach after.",
    sculptDepth:
      "Cuts the sculpt bands by up to 30 dB, or lifts them by up to 15 dB.",
    sculptCount: "How many sculpt bands there are.",
    sculptSpread:
      "How far apart the bands are: each is this many times the one below.",
    sculptRes: "How narrow the bands are.",
    sculptMode:
      "Bell: peaks and dips. Phaser: all-pass notches with feedback. Comb: a comb filter tuned to the first band.",
    midGain: "The level of the mid above the crossover.",
    sideGain: "The level of the side above the crossover.",
    xover: "Mono below: everything under this frequency is mono.",
    subSplit:
      "Where the sub and growl divide, as a multiple of the note, kept within 30 to 400 Hz.",
    fit: "Turns the sub’s phase against the growl.",
    subWarmth: "Adds the sub’s 2nd and 3rd harmonics.",
    subLevel: "The sub’s level.",
    growlLevel: "The level of everything above the sub split.",
    squash:
      "A three-band compressor on the growl that lifts quiet detail and holds peaks. At 0 it leaves the level untouched.",
    ampAttack: "The amplitude envelope’s attack.",
    ampDecay: "The amplitude envelope’s decay to Sustain.",
    ampSustain: "The level held while a note is held.",
    ampRelease: "How long a note takes to fade after it is released.",
    ampVelocity:
      "How much quieter a soft note plays. At 0 every note is full level.",
    limit:
      "Holds the output at or under the ceiling. Off, a soft knee from +6 dBFS and a hard cap at +12 dBFS stay.",
    ceiling: "The output’s level; it only turns it down.",
    quality:
      "How far the voices are oversampled. Presets don’t change it, and undo skips it.",
    "mod{n}On": "Turns the modulator on. Off, it sends nothing.",
    "mod{n}Rate":
      "The modulator’s length, from 32 bars to 1/32, in every mode but Free and Free R.",
    "mod{n}Phase": "Where the modulator’s cycle starts.",
    "mod{n}Depth":
      "How far the modulator moves what it is routed to; negative turns it upside down. The only one of its values offered to host automation.",
    "mod{n}Shape":
      "The modulator’s wave. Custom plays the drawn curve, Drift is a smooth random walk, and ADSR a rise, fall, plateau and release.",
    "mod{n}Follow":
      "Own, or another modulator whose shape this one plays at Ratio.",
    "mod{n}Ratio": "How fast a follower runs against its leader.",
    "mod{n}Mode":
      "Sync follows the host’s position; Retrig restarts on each note; Envelope plays once from the note; Free and Free R run in Hz, Free R restarting on each note.",
    "mod{n}Hz": "The modulator’s rate in the Free modes.",
    "mod{n}Sustain":
      "In Envelope mode, where the shape holds while the note is held.",
    "mod{n}Loop":
      "In Envelope mode, repeats the shape up to the sustain point while the note is held.",
    "mod{n}Feel":
      "Plays the length straight, dotted (×1.5) or as a triplet (×2/3).",
    "mod{n}Speed":
      "Reads the cycle faster or slower, in musical steps from ÷4 to ×4.",
    "mod{n}Swing":
      "Delays every second sixteenth, in Sync and Retrig: 50% is straight, 75% the most.",
    playMode: "Mono retriggers every note; Legato ties overlapping notes.",
    glideMode:
      "Legato glides only between tied notes; Always glides from the last note every time.",
    bendRange: "The pitch wheel’s range.",
    octave: "Shifts the instrument by whole octaves.",
  },
};

export default manual;
