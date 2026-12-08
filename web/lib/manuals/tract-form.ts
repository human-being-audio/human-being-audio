// Tract Form's manual: its pages and every parameter, as products/tract-form's code makes them
// (core/include/tf, engine/src, ui/src, plugin/src).
import type { ProductManual } from "../manuals.ts";

const manual: ProductManual = {
  intro: [
    "Tract Form is a monophonic sub-locked bass synthesizer. One master sine drives everything: two voices spanning analog saws, a seven-saw stack and formant-shaping FM cross-mix into a vocal tract with seven formant-sequence trajectories, an oversampled wavefolder, a dual pitch-tracked sixteen-model filterbank and an all-pass phase disperser with a high-shelf Air band, while a sub locked to the master’s phase holds the low end steady whatever the growl above it does.",
    "Every stage follows the note. Filter cutoffs are set in harmonics, the sculpt bands sit on the harmonics, and the sub split is a multiple of the fundamental, so a patch keeps its character from one note to the next.",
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
        "The voicing column: VOICE is Mono, which retriggers every note, or Legato, which ties overlapping notes. PORTAMENTO is Legato, gliding only between tied notes, or Always, gliding from the last note every time. BEND sets the pitch wheel’s range, and an RPN 0 message from your controller can set it too. OCTAVE shifts the instrument from −2 to +1 octaves, and QUALITY oversamples the voices 2×, 4× or 8×. ON RENDER sets the step a bounce or export plays at when your host renders offline: As live, or a step above the one you play at. Your session keeps it, presets and A/B leave it as it is, and a host that renders in real time plays the live step. Glide curve shapes the glide from an analog exponential snap (negative) through linear (0 %) to a smooth S-curve (positive), and the glide graph draws how the pitch arrives. Sustain (CC64) holds notes.",
        "AMP is the amplitude envelope, with Velocity setting how much a soft note is quieter. PITCH PUNCH starts each note up to 24 semitones sharp and falls to pitch within Punch time; it is struck harder by harder notes. Beat sets how fast the reese beats, by scaling both voices’ detune. With Beat lock on, the voices beat in time instead: Beat picks a division from 8 bars to 1/32, and the voices sit a constant distance in Hz from each other, so they beat once per division at any note.",
      ],
      sections: ["Play"],
    },
    {
      title: "Voices",
      body: [
        "Two voices, A and B, make the reese. Each plays one of eight models — Sine, Saw, Pulse, PD, a seven-saw stack (Hyper), or three formant-shaping FM carriers (FS All, FS Odd and FS Res) — with its own shape, phase, ratio and detune, and each is phase-modulated by the master sine. A PM and B PM set how far, and Coupling scales both, up to 8 radians. Reese cross blends A and B symmetrically before the wavefolder for classic intermodulation beating, and Cross FM applies damped voice-to-voice FM (positive) or ring modulation (negative). Drag a voice’s handle sideways for its phase and up and down for its shape. Changing a model crossfades rather than clicks.",
        "STACK plays up to seven copies of each voice, detuned apart by Spread. Restart the phase on each note starts every note at the same phase, so the attack is the same each time; if the last note is still sounding, it fades out over a millisecond first. The top right shows the beat in cents, or with Beat lock on, its division and rate in Hz.",
      ],
      sections: ["Voices"],
    },
    {
      title: "Tract",
      body: [
        "The tract is a vocal tract: five parallel formant filters, plus an Unvoiced breath and fricative generator that tracks the upper formant. MODE picks classic two-vowel morphing (Vowel: FROM and TO across a, æ, e, i, o and u) or one of seven formant-sequence (FSeq) trajectories (Oiyai, MyaOh, Yeeah, FreeForm, UooLha, Boom and Blaster), scrubbed smoothly by Morph while keeping loudness even. Tract mixes it in, Shift moves every formant up or down by up to two octaves, and Q makes them broader or narrower. Drag the FORMANTS display sideways for Shift and up and down for Q, and drag the VOWELS or FSEQ PATH chart for Morph.",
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
        "The dual filter follows the note: Reach sets Filter 1’s cutoff in harmonics of the fundamental (2nd to 256th) across sixteen models — Clean (plain 24 dB/octave low-pass), Ladder, Sallen-Key, Low-pass, Notch, Post-P1, LP 24, HP 12, BP 12, BP 24, Peak, Allpass, Vowel, Stagger 5, Comb+ and Comb−. Filter 2 adds a second pitch-tracked filter (including FreqShift) wired in Serial, Parallel, Inter-Fold (Filter 1 before the wavefolder, Filter 2 after it) or Split (low band through Filter 1, high band through Filter 2 at the crossover set by F mix). Drag either handle on the RESPONSE display sideways for its cutoff and up for its resonance.",
        "PLACE puts the filterbank before the fold or after it (Inter-Fold places Filter 1 pre-fold and Filter 2 post-fold automatically). Before the fold, a clean low-pass at four times Reach bounds the fold’s output, drawn faint on the display.",
      ],
      sections: ["Filter"],
    },
    {
      title: "Sculpt",
      body: [
        "Sculpt is a bank of up to six bands set on the harmonics, after the filter and Weight. Sculpt places the first band from the 1.5th to the 48th harmonic, and each further band is Spread times higher. Depth cuts them by up to 30 dB or lifts them by up to 15. Resonance narrows them.",
        "Bell is a set of peaks and dips. Phaser makes them all-pass notches with feedback, Comb tunes a comb filter to the first band, and Disperse cascades up to twelve all-pass stages for elastic phase dispersion and laser transients (its plot draws group delay in milliseconds). Air adds an oversampled pitch-tracked high-shelf boost for modern top-end presence without aliasing or low-end phase shift. A dashed REACH line shows where the filter’s cutoff falls among the bands.",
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
        "The matrix holds forty-eight routes, each with an optional response curve and a Via source that scales its depth live. Its sources are the six modulators, Velocity, Note (0 at C2, reaching ±1 three octaves either side), Wheel (CC1), Pressure (channel, poly or MPE), Slide (CC74 or MPE), Random (drawn per note) and the eight macros. Its destinations are Tract Form’s continuous values, grouped as Play, Voices, Tract, Fold, Filter, Sculpt, Sub, Output and Movement; choices, switches and the macros are not destinations. Routes, response curves, Via assignments and macro names are saved with the preset and the session.",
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
      "The first eight host parameters, so a controller’s first bank holds them.",
    beatLock: "Beat’s divisions run from 8 bars to 1/32.",
    tractShift: "Formants stay within 60 Hz to 18 kHz.",
    tractPos: "Pre is before the fold, Post after it.",
    filterType: "Sixteen models: Clean, Ladder, Sallen-Key, Low-pass, Notch, Post-P1, LP 24, HP 12, BP 12, BP 24, Peak, Allpass, Vowel, Stagger 5, Comb+ and Comb−.",
    filterPos: "Pre is before the Tract and fold, Post after them.",
    filterRouting: "Serial, Parallel, Inter-Fold (Filter 1 pre-fold, Filter 2 post-fold) or Split.",
    sculptMode: "In order: Bell, Phaser, Comb and Disperse.",
    growlLevel: "The growl is everything above the sub split.",
    squash: "At 0 it leaves the level untouched.",
    limit: "That soft clip tops out at +12 dBFS.",
    quality: "Presets don’t change it, and undo skips it.",
    "mod{n}Depth": "The only one of its values offered to host automation.",
    "mod{n}Shape":
      "Custom plays the drawn curve and Drift is a smooth random walk; ADSR is a rise, fall, plateau and release.",
    "mod{n}Mode": "In order: Sync, Retrig, Envelope, Free and Free R.",
  },
};

export default manual;
