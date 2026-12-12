// Tract Form's manual: its pages and every parameter, as products/tract-form's code makes them
// (core/include/tf, engine/src, ui/src, plugin/src).
import type { ProductManual } from "../manuals.ts";
import { ON_RENDER } from "./kit.ts";

const manual: ProductManual = {
  intro: [
    "Tract Form is a monophonic rolling bass and vocal-tract synthesizer. Two full-range bass voices feed a zero-hollowing physical vocal tract, an anti-aliased wave shaper, a dual keytracked Hz sixteen-model filterbank, six harmonic Sculpt bands and a four-phase Dimension stereo chorus — shaped by snappy Amp and Filter/Tract ADSR envelopes over a phase-locked mono sub.",
    "Hold a low note and sweep the Hero Stage 2D X/Y Vocal Field: sideways glides through organic anatomical vowels without hollowing out the fundamental, while up and down opens the vocal chest, filter cutoff, warmth and stereo bloom.",
  ],
  quickStart: [
    "Insert Tract Form on an instrument track and play a bass line. It is monophonic: in Legato mode, overlapping notes tie cleanly without retriggering envelopes, and releasing a note returns to the one still held.",
    "No keyboard to hand? Hold the stage’s note readout to play F1.",
    "Drag the Hero Stage waveform: sideways moves Morph X across the vocal tract and up and down moves Morph Y across vocal openness, filter cutoff and warmth (and feeds the Pad X and Pad Y matrix sources). Double-click it to reset both.",
    "Click a station on the stage (Play, Voices, Tract, Fold, Filter, Sculpt, Sub or Output) to open its page in the deck below.",
    "Open the library from the preset name. Every factory preset across Rollers, Classic, Vocal, Reese, Sub and Pluck & Stab has its own eight macros; move them first.",
    "On the Output page, click Bounce WAV to render four bars of the last note you played. When it is ready, drag the WAV onto a track.",
  ],
  examples: [
    {
      title: "Keep a Reese rolling through an octave jump",
      preset: "Two Saw Roller",
      setup:
        "Loop a two-bar drop at 172 BPM. Play MIDI 29 for the first bar and 41 for the second, both at velocity 100. Listen for the beating speeding up as the line jumps an octave.",
      steps: [
        "Open Matrix and pull Motion to 0%. On Voices set Drift to 0%. Leave both saws at ratio 1× and Osc mix at 50% so you can hear them moving against each other.",
        "On Play switch on Beat lock and set Beat to 50%. Open Voices again. Both readouts should say 1/2, with one voice about 0.72 Hz flat and the other 0.72 Hz sharp.",
        "The gap between them now stays about 1.43 Hz on either note. Count two cycles per bar against the snare. Try Beat at 62.5% for a quarter-note roll.",
        "Return to 50% and bring Motion up to 25% to hear the vowel travel over that slower pulse.",
      ],
      listen:
        "Mute the drums across the octave jump. If a second wobble makes the pulse hard to follow, turn Dimension down from 22% to 0% on Sculpt.",
      controls: ["beatLock", "beat", "drift", "motion", "chorus"],
    },
    {
      title: "Play a slide and a fresh syllable in one bar",
      preset: "Silky Vocal Glide",
      setup:
        "Fit a rising bass answer between two vocal lines at 170 BPM. Use three notes of equal velocity. The first two share a single vowel gesture and the third should speak again.",
      steps: [
        "In Live, start MIDI 29 on beat one and MIDI 36 on beat two. Extend 29 one sixteenth into 36. End 36 one sixteenth before beat three, then play 32 on beat three.",
        "On Play leave Voice on Legato and change Portamento from Always to Legato. Set Glide to 95 ms. The overlap carries the pitch up while the gap lets the third note start on pitch.",
        "Set Env 2 decay to 180 ms and sustain to 10%. Keep the preset’s Env 2 route to Morph X. The envelope now moves the vowel across the field while Env → Tract opens it vertically.",
        "Shorten the first note to leave a gap before beat two. Hear the extra attack, then restore the overlap.",
      ],
      listen:
        "Solo the phrase and count the two attacks. If the rise swallows beat two against the drums, shorten Glide to 55 ms and leave the overlap in place.",
      controls: ["playMode", "glideMode", "glide", "fEnvDecay", "fEnvTract"],
    },
  ],
  layout: [
    "The window is the studio’s: the top bar, the stage, the deck of pages and the macro bar. The stage holds two periods of the sound over a live 10-section vocal-tract tube silhouette, read from a rising zero crossing of the master: the sub in ink, the body faint and the output lit, with the spectrum under them. The reticle on it shows Morph X and Morph Y as set (a ring) and as played (a dot). Along the stage are the eight stations, each with its value line and a small picture; click one to open its page. The source strip is captioned Motion and holds Mod 1 to 6, Env 2, Pad X, Pad Y, Vel, Note, Wheel, Press, Slide, Rand and the matrix.",
    "The macro bar’s right end sums up the voicing and opens the Play page, where it lives. Tract Form opens on the Voices page at 1280 × 800, or smaller where the screen needs it (80 % on a 1366 × 768 laptop); the size at the top bar’s right end opens a menu from 70 % to 200 %, and the session keeps the size.",
  ],
  pages: [
    {
      title: "Play",
      body: [
        `The voicing column: VOICE is Mono, which retriggers every note, or Legato, which ties overlapping notes. PORTAMENTO is Legato, gliding only between tied notes, or Always, gliding from the last note every time. BEND sets the pitch wheel’s range, and an RPN 0 message from your controller can set it too. OCTAVE shifts the instrument from −2 to +1 octaves, and QUALITY oversamples the voices 2×, 4× or 8×. ${ON_RENDER} Glide curve shapes the glide from an exponential snap (negative) through linear (0 %) to an S-curve (positive). Sustain (CC64) holds notes.`,
        "AMP is the playable amplitude ADSR envelope, with Amp vel setting velocity sensitivity. ENV 2 is the dedicated Filter and Tract ADSR envelope, with Env → Cut, Env → Tract and Env 2 vel; it is also a modulation source in the matrix. PITCH PUNCH starts each note up to 24 semitones sharp and falls to pitch within Punch ms. Beat scales the voices’ detune; with Beat lock on, Beat picks a musical division from 8 bars to 1/32 so the voices beat once per division at any note.",
      ],
      sections: ["Play"],
    },
    {
      title: "Voices",
      body: [
        "Two full-range voices, A and B, feed the instrument. Each plays one of eight models — Saw, Glottal (band-limited Rosenberg vocal-cord pulse), Tri, Pulse, Sine, Soft PD, a seven-saw stack (Hyper) or Formant — with its own shape, phase, ratio and detune. Osc mix crossfades A and B, Drift adds slow independent organic pitch movement, Reese cross blends A and B symmetrically before the shaper for classic beating, and Cross FM applies damped voice-to-voice FM (positive) or ring modulation (negative). Coupling, A PM and B PM optionally phase-modulate either voice from the master sine. Drag a voice’s handle sideways for phase and up and down for shape.",
        "STACK plays up to seven copies of each voice, detuned apart by Spread. Phase reset starts every note at a consistent phase for punchy attacks; if the last note is still sounding, it crossfades smoothly first.",
      ],
      sections: ["Voices"],
    },
    {
      title: "Tract",
      body: [
        "Three zero-hollowing vocal-tract acoustic models that stay strictly flat at sub-bass frequencies: Tube (10-section physical Kelly-Lochbaum vocal-tube waveguide with closed-form DC lock), Formant (4-stage cascaded all-pole resonant low-pass tube) and Cavity (6-pole polar-morphed bass cavity). VOWEL A and VOWEL B pick the X-axis vowel endpoints (at the default u → e pair, Morph X glides smoothly across all five vowels u → o → a → æ → e; custom pairs morph cleanly between those two vowels). Morph Y shifts vocal chest openness, Tract mixes the vocal tract in, Size shifts formants up or down by up to two octaves, Focus shapes resonance, and Breath adds formant-tracked unvoiced air.",
        "The VOCAL FIELD · X / Y pad stays synced 1:1 with the Hero Stage waveform pad. Drag the centre frequency response handle sideways for Size and up and down for Focus. PLACE puts the tract before the fold (Pre) or after it (Post).",
      ],
      sections: ["Tract"],
    },
    {
      title: "Fold",
      body: [
        "An anti-aliased wave shaper and folder run at the oversampled rate. TYPE picks one of eleven curves, defaulting to warm Tube saturation (`Fold`, `Sine`, `Tube`, `West Fold`, `Clip`, `Parabolic`, `Asym 7:1`, `Asym 4:1`, `Digital Wrap`, `Rectifier`, `Soft Bounce`). Drive pushes the voices into it, Asym adds even-harmonic asymmetry, and Warp blends the shaped signal with the clean voice. The TRANSFER display shows the curve (drag it for Drive and Asym), and ON A SINE shows what it does to a sine (drag it for Warp).",
        "FEEDBACK feeds the voices back into their own phase modulation through a delay timed in cycles of the note (a quarter to four) so it stays in tune. Weight tilts the spectrum darker above a note-tracked pivot.",
      ],
      sections: ["Fold"],
    },
    {
      title: "Filter",
      body: [
        "A keytracked Hz dual filterbank spanning 28 Hz to 18 kHz across sixteen models — Clean (24 dB/octave low-pass), Ladder, Sallen-Key, Low-pass, Notch, Post-P1, LP 24, HP 12, BP 12, BP 24, Peak, Allpass, Vowel, Stagger 5, Comb+ and Comb−. Keytrack sets how far Filter 1 follows the note pitch (0–100 %). Filter 2 adds a second Hz filter (including FreqShift) wired in Serial, Parallel, Inter-Fold (Filter 1 pre-fold, Filter 2 post-fold) or Split (low band through Filter 1, high band through Filter 2 around the crossover set by F mix). Drag the handle on RESPONSE sideways for Cutoff and up for Resonance.",
        "PLACE puts the filterbank before the fold or after it (Inter-Fold places Filter 1 pre-fold and Filter 2 post-fold automatically).",
      ],
      sections: ["Filter"],
    },
    {
      title: "Sculpt",
      body: [
        "Sculpt combines a six-band pitch-tracked harmonic bank with Air presence and a four-phase Dimension stereo chorus. Sculpt places the first band from the 1.5th to the 48th harmonic, Spread sets the ratio between bands, Depth cuts up to 30 dB or boosts up to 15 dB, and Resonance narrows them across Bell, Phaser, Comb and twelve-stage all-pass Disperse (whose plot draws group delay in milliseconds).",
        "Air adds an oversampled pitch-tracked high-shelf boost for smooth presence without aliasing. Dimension adds lush BBD-style stereo chorus strictly above the Mono Below crossover, with Dim rate setting its LFO speed. A dashed CUTOFF line marks where Filter 1 sits among the harmonic bands.",
      ],
      sections: ["Sculpt"],
    },
    {
      title: "Sub",
      body: [
        "The sub follows the master sine’s phase so it never drifts against the body above it. SUB OCTAVE chooses Unison or −1 oct. SUB BYPASS blends continuously between cohesive fused mode (0 %, where the sub joins the voices through the filter and saturation with zero hard clipping) and isolated split-sub mode (100 %, where the sub bypasses processing on its own clean path below Sub split while Body carries everything above).",
        "Sub sets the sub level, Warmth adds 2nd and 3rd harmonics, Split places the harmonic crossover (1.5× to 6× the fundamental, kept within 30 to 400 Hz), and Fit rotates the sub’s phase against the body.",
      ],
      sections: ["Sub"],
    },
    {
      title: "Output",
      body: [
        "Everything below Mono below (60 to 250 Hz, −48 dB/octave crossover) is strictly mono. Above it, Mid and Side set the stereo balance and Width spreads the stereo image: at 0 % the output is completely mono. Squash is a three-band compressor on the upper band that lifts quiet detail and holds peaks; at 0 % it leaves the level untouched. The phase scope and correlation meter show the stereo picture.",
        "Ceiling sets the output’s level and only ever turns it down. Limit at the ceiling engages the look-ahead true-peak limiter. With Limit off, a soft knee starts at +6 dBFS and caps at +12 dBFS.",
        "Bounce WAV renders four bars of the last note you played, at 16× oversampling, at the last tempo and the host’s sample rate, with no tail so the file loops cleanly. Drag it straight onto a DAW track from Drag WAV.",
      ],
      sections: ["Output"],
    },
    {
      title: "Motion",
      body: [
        "Six modulators, Mod 1 to Mod 6, each with its own page. Each has a shape (Sine, Triangle, Ramp up, Ramp down, Square, Steps, Custom, Drift or ADSR), a mode (Sync, Retrig, Envelope, Free or Free R), a length or rate, Feel, Speed, Phase, Swing and Depth. Follow makes a modulator play another’s shape at a ratio. Motion scales what every modulator sends.",
        "The matrix holds forty-eight routes, each with an optional response curve and a Via source that scales its depth live. Its sources are Mod 1 to 6, Env 2, Pad X, Pad Y, Velocity, Note, Wheel (CC1), Pressure (channel, poly or MPE), Slide (CC74 or MPE), Random and the eight macros, routed to 101 continuous destinations. Routes, response curves, Via assignments and macro names are saved with the preset and the session.",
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
    tractMode:
      "In order: Tube (10-section physical waveguide), Formant (4-stage all-pole) and Cavity (6-pole polar morph).",
    tractShift: "Formants stay within 40 Hz to 10 kHz.",
    tractPos: "Pre is before the fold, Post after it.",
    filterType:
      "Sixteen models: Clean, Ladder, Sallen-Key, Low-pass, Notch, Post-P1, LP 24, HP 12, BP 12, BP 24, Peak, Allpass, Vowel, Stagger 5, Comb+ and Comb−.",
    filterPos: "Pre is before the Tract and fold, Post after them.",
    filterRouting:
      "Serial, Parallel, Inter-Fold (Filter 1 pre-fold, Filter 2 post-fold) or Split.",
    sculptMode: "In order: Bell, Phaser, Comb and Disperse.",
    subFuse:
      "0 % fuses the sub through the voice; 100 % isolates a clean bypassed sub bus.",
    growlLevel: "Sets the level of the main voice body above the sub.",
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
