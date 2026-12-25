// Vitrelith's manual: its 3D Vitrelith Waveguide & Chladni Plate stage, Formant Skirt & Filter spectrum,
// six deck pages, 4-lane Free EG, Motion modulators, and every parameter, matching products/vitrelith.
import type { ProductManual } from "../manuals.ts";
import { MICROTUNING, MPE_PLAY, ON_RENDER } from "./kit.ts";

const manual: ProductManual = {
  intro: [
    "Vitrelith is a 12-voice polyphonic physical-modeling, variable phase-modulation (VPM), and formant-exciter synthesizer. Each voice combines six physical exciters and keytracked unvoiced formant noise with four pitch-stable VPM carriers and a clean pitch-locked sub anchor.",
    "Excitation drives a phase-delay-compensated dispersive waveguide and a 16-mode 2D modal body in Series, Parallel, Coupled, or Split routing, followed by an exact-response 3-band formant skirt cavity, seven small-signal-verified nonlinear sculpt filters with antiderivative-antialiased stage warmth, and a two-stage Early Room plus 4-line Hadamard Glide Diffusion Chamber.",
  ],
  quickStart: [
    "Load Vitrelith on a MIDI instrument track. A new instance opens on Init (Mallet exciter and VPM Fold feeding a Pluck String waveguide and Glass Plate body).",
    "Play from a MIDI keyboard or MPE controller while using the 3D Acoustic Chamber on the left as a dedicated XY performance pad (Touch Play defaults to Off so mouse drags modulate without interrupting played notes). For mouse-only audition, click HOLD to latch a chord hands-free, or click TOUCH OFF to enable PLAY · MIN7 touch audition (scroll wheel or Shift + click cycles among six chord voicings).",
    "Drag across the 3D Vitrelith Waveguide and Chladni Plate to sweep Strike Position (X) and Exciter Force (Y), hold Shift + drag horizontally for Waveguide Dispersion, scroll the wheel to step through the six waveguide models, or drag the amber MORPH slider beneath the plate for 1-gesture acoustic morphing.",
    "Drag the glowing teal F orb on the Formant & Filter spectrum to sweep Vowel (X) and Skirt sharpness (Y) with the wheel adjusting Formant Shift, drag the cerise P orb for Filter Cutoff and Resonance with the wheel adjusting Stage Drive, click SERIES / PARALLEL / COUPLED / SPLIT to rewire the dual resonators, and drag the amber orb on the 16-Mode Body card for Material Morph and Inharmonicity.",
    "Click REC on the stage to capture live 2D Strike Position and Force gestures into Lanes 1–2 of the 4-lane tempo-synced Free EG Gesture Looper, or click the WAV chip to bounce a stereo chord stem. When the chip reads WAV ↗, drag it onto your DAW timeline or desktop.",
    "Open the preset library from the top bar to browse 100 factory presets. Each sound has eight named macros. The first makes its signature move. Sequences includes one-, two- and four-bar patterns.",
    "Try Phantom Tines in Glass. Play a short chord and raise Chisel. The quartz body rises as the filter closes. For a sustained sound, choose Paper Cathedral in Voices. Hold a chord, turn Chant to shift the vowels, then raise the wheel to deepen their movement.",
  ],
  examples: [
    {
      title: "Turn one bass note into a two-bar conversation",
      preset: "Talking Formant Bass",
      setup:
        "Leave a two-bar hole in the main Reese and hold MIDI note 41 through it. Start exactly on beat one. Use a single note so the Free EG can finish its return trip.",
      steps: [
        "Open the matrix and trace the two formant routes. Mod 1 moves Formant Vowel. Free 4 shifts the formants together. Leave the wheel down to keep Morph out of the comparison.",
        "On MORPH·EG, switch FREE EG MODE to Off. Count four rising vowel sweeps across two bars from Mod 1’s half-note ramp.",
        "Select F4 · FORM. Set GESTURE LENGTH to 1 Bar, FREE RATE to ×1 and the mode to Ping-Pong. Draw low across the first half, climb sharply on beat three and finish high. Bar two reads that drawing backwards while the vowel ramp keeps rising.",
        "Split the MIDI note at the bar line for one pass. The second attack restarts the gesture. Join the notes again to recover the reply.",
      ],
      listen:
        "Solo the bass and compare the first and last beats. If the middle sounds pinched, reduce the Free 4 to Formant Shift route from +42% to +20%.",
      controls: [
        "formantVowel",
        "formantShift",
        "mod1Rate",
        "freeEgLength",
        "freeEgMode",
      ],
    },
    {
      title: "Put a pitched metal pickup before the snare",
      preset: "Coupled Plate Clang",
      setup:
        "At 172 BPM, put two short hits on the two sixteenths immediately before the snare on beat four. Use MIDI note 65 at velocities 48 and 112. Make each note a thirty-second long.",
      steps: [
        "On SPACE, zero MICRO ROOM and GLIDE TANK. In EXCITER turn VPM DIR down to 0%. Leave VPM to Body at 78% so that oscillator still drives the resonators.",
        "Keep the Coupled routing. In RESONATOR lower COUPLING to 35%, then in EXCITER set HARDNESS to 45%. Velocity raises both. Lower starting values let the second strike hit harder and feed more of the steel sheet’s vibration back into the tube.",
        "Set BODY DECAY to 180 ms and WG DECAY to 320 ms. In VOICING set AMP RELEASE to 70 ms to trim both tails as the snare comes in.",
        "Bring the break back. Move both hits up seven semitones if the pickup needs a higher answer in the second bar.",
      ],
      listen:
        "Mute the snare for one pass. If the two hits merge, shorten AMP RELEASE to 35 ms and keep the stronger second velocity.",
      controls: [
        "vpmDirect",
        "vpmToRes",
        "wgCoupling",
        "excHardness",
        "ampRelease",
      ],
    },
  ],
  layout: [
    "The top bar holds Vitrelith’s suspended string mark (click for About), the preset selector and library toggle, CPU load, Mutate and its amount, A/B compare, Undo/Redo, window scale, and stereo peak/gain-reduction meters.",
    "The stage pairs the 3D Vitrelith Waveguide and Chladni Plate chamber on the left (incandescent cerise ribbon, ice-teal 2D standing-wave nodal grid, voice telemetry, TOUCH / HOLD / REC / WAV controls, and the amber MORPH bar) with the Formant Skirt & Sculpt Filter spectrum at top right (live 48-band output spectrum overlaid with analytical formant, filter, and composite response curves).",
    "Below the spectrum sit the interactive 16-Mode Body harmonic spectrum card (eight physical materials with Morph × Inharmonicity drag) and the Chamber Bloom monitor (live M/S Lissajous vectorscope, 12-voice grid, and stereo phase correlation meter).",
    "Below the stage sit six station tabs (EXCITER, RESONATOR, BODY·FORM, SPACE, VOICING, MORPH·EG) beside the draggable modulation source strip (M1–M4, F1–F2, Mrp, MEnv, Vel, Key, Whl, AT, Sld, Matrix). Drag any source onto a control to route it, or click a station to open its deck page above the eight-macro bar.",
  ],
  pages: [
    {
      title: "Exciter (Hybrid Physical & VPM)",
      body: [
        "Exciter A offers six velocity-responsive physical models (Mallet, Pick, Bow, Breath, Scrape, and Click) paired with keytracked two-band unvoiced formant noise (Noise Hz and Skirt) and strike-position comb filtering.",
        "Exciter B adds four pitch-stable VPM modes (VPM Fold, Feedback Osc, Ring Sync, and Cross Phase) with optional Harmonic VPM Ratio Lock, independent Resonator and Direct send levels, and a clean pitch-locked Sub Anchor (-1 Oct or -2 Oct) that bypasses inharmonicity and dispersion.",
      ],
      sections: ["Exciter"],
    },
    {
      title: "Resonator (Dispersive Waveguide)",
      body: [
        "Choose among six phase-delay-compensated waveguide models (Pluck String, Bowed String, Open Bore, Brass Lip, Single Reed, and Metal Tube) whose Thiran fractional delay, cascaded dispersion allpasses, loop damping filter, and 4 Hz DC blocker are jointly compensated so fundamental tuning tracks within 1 cent across C1–C6.",
        "Sculpt decay (40 ms to 16 s), high-frequency damping, physical stiffness dispersion, passive zero-phase loop nonlinearity, bidirectional waveguide-to-body coupling, and four resonator topologies (Series, Parallel, Coupled, Split).",
      ],
      sections: ["Waveguide"],
    },
    {
      title: "Body & Formant (16-Mode Plate & Sculpt Filter)",
      body: [
        "The 16-mode complex-phasor modal body models eight physical materials (Glass Plate, Steel Sheet, Hollow Wood, Marimba Bar, Stretched Latex, Quartz Rod, Bowed Bell, and Chladni Plate) with continuous Morph, Inharmonicity, Decay, Tilt, and ±24 st Tuning.",
        "Signals pass through an exact-response 3-band parallel Formant Skirt cavity (morphing smoothly through A, E, I, O, U, Chrome, and Hollow stops with ±24 st formant shift and bandwidth Skirt) and seven small-signal-verified post-filters (Clean LP 24, Warm LP 24, Scream LP 18, Morph 12, BP 24, HP 24 and Notch, or Bypass) with ADAA2 stage saturation (or LP–BP–HP morphing in Morph 12), Filter Keytrack, and Filter Env sweep.",
      ],
      sections: ["Modal Body", "Formant & Filter"],
    },
    {
      title: "Space & Output (Acoustic Chamber)",
      body: [
        "Acoustic Chamber chains a 6-tap Early Room diffuser into a 4-line Hadamard unitary Glide Diffusion Tank with Size, Decay, Damp, stereo Spin, and ±12 semitone pitch-shimmer Glide, flushing stale feedback cleanly whenever muted.",
        "Output provides stereo width control, smoothed gain staging, an optional linked soft-ceiling safety limiter with live gain-reduction metering, and Stage Touch Play control.",
      ],
      sections: ["Chamber & Output", "Setup", "Macros"],
    },
    {
      title: "Voicing & Envelopes",
      body: [
        `The left column holds Vitrelith’s standard voicing controls: VOICE (Poly, Mono, Legato), PORTAMENTO (Always or Legato), BEND range up to ±48 semitones with per-voice MPE, OCTAVE, and 1×/2×/4× HIIR polyphase oversampling QUALITY. ${ON_RENDER} ${MICROTUNING}`,
        MPE_PLAY,
        "Try Chrome Modular Pluck. Hold two notes and wait for the pick to fade. Press into one finger to draw a second sound out of the string without a new attack. Slide along the string to move the point of contact. Try the same gesture on Bowed Crystal Cathedral for a sustained swell. A fast lift adds damping. These gestures act on the physical model even with an empty matrix.",
        "The centre arranges interactive Amp and Mod ADSR graphs above the live Glide curve and 1/2/3/5-voice stereo Unison selector, paired with precision envelope tapes and independent velocity-to-exciter and velocity-to-amp scaling.",
      ],
      sections: ["Voicing", "Envelopes"],
    },
    {
      title: "Morph & Free EG Gestures",
      body: [
        "The 1-gesture MORPH macro smoothly interpolates exciter force, strike position, hardness, VPM harmonics, waveguide dispersion and nonlinearity, modal body morph, and formant vowel/skirt simultaneously as scaled by MORPH DEPTH, alongside Unison Detune, Mod Envelope Sustain/Release, and Mod 1–2 Speed controls.",
        "The 4-lane Free EG Gesture Looper (Free 1 to Free 4) runs in Off, One-Shot, Loop, or Ping-Pong mode synced to host tempo from 1/2 Bar to 8 Bars with a stepped ÷4–×4 Rate multiplier. Draw directly on the lane canvas or capture live 2D Strike Position and Force gestures from the stage using REC, then route Free 1–4 anywhere in the modulation matrix.",
      ],
      sections: ["Morph & Gestures"],
    },
    {
      title: "Motion and the Matrix",
      body: [
        "Four Motion lanes (Mod 1 to Mod 4) offer stock waveforms, drawable Bezier curves, tempo-synced or free timing, Follow ratio linking, and a shared shape library.",
        "The 48-slot modulation matrix routes Mod 1–4, Free 1–4, Morph, Mod Env, Amp Env, Velocity, Key, Voice Random, Pitch Bend, Mod Wheel, Aftertouch, MPE Slide, and all eight macros to any continuous destination, each with its own response curve and optional via scaling source.",
      ],
      sections: ["Motion", "Mod 1", "Mod 2", "Mod 3", "Mod 4"],
    },
  ],
  parameters: {
    "macro{n}":
      "The first eight host parameters so hardware controllers map all eight performance macros on Bank 1.",
    excPos:
      "Moves the strike or bow point along the waveguide feedforward comb from bright bridge harmonics (5%) to hollow midpoint (50%).",
    wgDispersion:
      "Adds cascaded allpass stiffness dispersion while keeping fundamental f0 phase-compensated within 1 cent.",
    wgCoupling:
      "Sets strictly passive bidirectional scattering strength and phase polarity between the waveguide and the 16-mode modal body in Coupled mode.",
    formantSkirt:
      "Tightens the Q and deepens the inter-band notch floor of the 3-band parallel formant cavity.",
    morph:
      "Single-gesture performance macro simultaneously sweeping physical exciter, VPM, waveguide, modal body, and formant state.",
    quality:
      "HIIR polyphase oversampling (1×, 2×, or 4×); presets, Undo, and A/B leave it untouched.",
    "mod{n}Speed": "Tempo multiplier on each Motion lane.",
  },
};

export default manual;
