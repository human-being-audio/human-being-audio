// Nitride's manual: its 3D Wavetable Crystal Ribbon, Dual Filter Refraction stage,
// six deck pages, Motion modulators, and every parameter, matching products/nitride.
import type { ProductManual } from "../manuals.ts";
import { MICROTUNING, MPE_PLAY, ON_RENDER } from "./kit.ts";

const manual: ProductManual = {
  intro: [
    "Nitride is a 12-voice polyphonic wavetable, thru-zero linear FM, and dual nonlinear-filter synthesizer. Each voice combines 32 band-limited mip-mapped wavetables and five phase or amplitude modifiers with pitch-stable thru-zero linear FM, balanced ring modulation, and six physical or digital Strike transient exciters.",
    "Signals pass through two nonlinear filter stages offering ten exact small-signal-verified topologies in Series, Parallel, Split, or Cross-FB routing around an antiderivative-antialiased inter-stage shaper, followed by a clean pitch-locked sub anchor and a three-stage Stereo Space chain (3-phase Symphonic Ensemble, 6-stage Stereo Phaser, and 8-tap Hadamard Crystal Echo).",
  ],
  quickStart: [
    "Load Nitride on a MIDI instrument track. A new instance opens on Init (Crystal Glass through parallel Sine LP 24 and Comb+ filters).",
    "Play from a keyboard or MPE controller and drag on the ribbon to move the sound. To audition with the mouse, click TOUCH OFF on the stage: a press on the ribbon then plays a note or chord (Shift-click the chip or scroll over it for Note, Min7, Maj7 or 9th; right-click it for its menu). Click HOLD to latch it hands-free while sculpting, whether Touch Play is on or not.",
    "Drag directly on the 3D Wavetable Crystal Ribbon to scan Wave Position vertically across the 16 slices (Y) and Modifier Warp horizontally (X), hold Shift + drag horizontally for Thru-Zero FM Index, or scroll the wheel over the ribbon to step through the 16 families in the selected bank.",
    "Drag either glowing pole orb (1 or 2) directly across the Dual Filter Refraction spectrum to sweep Cutoff and Resonance, click SERIES / PARALLEL / SPLIT / CROSS-FB to switch filter routing, and drag across the Opal Gold Shaper card for Inter-Stage Drive × Audio-Rate Filter FM.",
    "Drag the WAV chip onto your DAW timeline or desktop to bounce and export a stereo chord stem directly from the live patch.",
    "Open the preset library from the top bar to browse 107 factory presets across Init, Keys, Pads, Plucks, Leads, Bass, Chords, and Textures, each with eight custom performance macros.",
  ],
  examples: [
    {
      title: "Get three hits from one chord",
      preset: "Dub Quartz Stab",
      setup:
        "At 160 BPM, strip the last two beats of a jungle break back to a hat. Put a single sixteenth on beat three in Nitride, stacking MIDI notes 56, 60, 63 and 67 over an F bass.",
      steps: [
        "In ENV, shorten AMP RELEASE to 65 ms. Pull the mod wheel down. The preset sends the wheel to both filter cutoff and echo feedback, which can disguise the rhythm.",
        "In SPACE, keep Sync Echo to Tempo on and change ECHO DIVISION from 1/8D to 1/4. Set ECHO MIX to 38%, DIFFUSE to 0% and ECHO FB to 0%.",
        "Count sixteenths from the stab. The right tap takes three quarters of the selected time, so it answers on the last sixteenth of beat three. The left tap lands on four.",
        "Bring ECHO FB up to 22% for a quieter reply across the stereo field. Let the break resume on the next downbeat.",
      ],
      listen:
        "Solo the chord and count the two replies with feedback at zero. If the second one blurs into the first, shorten AMP RELEASE to 30 ms before adding feedback again.",
      controls: [
        "ampRelease",
        "echoDiv",
        "echoMix",
        "echoDiffusion",
        "echoFeedback",
      ],
    },
    {
      title: "Give a sustained bass a short FM knock",
      preset: "Zero House Bass",
      setup:
        "Loop a two-bar break at 172 BPM. In the first bar put a long F on MIDI note 29 just after the kick. In the second, break that note into three separate eighths at the same velocity.",
      steps: [
        "On OSC B, turn OSC B LEVEL and STRIKE LVL down to 0%. That takes out the direct sine and the pluck. B still drives A through the FM circuit.",
        "With the mod wheel down, reduce TZ-FM DEPTH from 42% to 8%. Open the matrix and find the preset’s positive Mod Env route to Thru-Zero FM. Leave it in place.",
        "Set MOD DECAY in ENV to 65 ms. The envelope starts fast and sustains at just 4%, so the extra harmonics recede while the note keeps playing.",
        "Automate TZ-FM DEPTH up to 24% for the last eighth, then back to 8% before the loop turns. The last note keeps more bite after the envelope falls.",
      ],
      listen:
        "Mute the drums. Compare the first attack with the middle of the long F. If it stays raspy, lower TZ-FM DEPTH to 3% there and keep the short decay.",
      controls: ["oscBLevel", "strikeLevel", "oscBFmAmt", "modDecay"],
    },
  ],
  layout: [
    "The top bar holds Nitride’s octahedral crystal mark (click for About), the preset selector and library toggle, CPU load, Mutate and its amount, A/B compare, Undo/Redo, window scale, and stereo peak/gain-reduction meters.",
    "The stage pairs the 3D Wavetable Crystal Ribbon on the left (16 isometric slices morphing between electric amethyst and glacial cyan, live modulated crest, voice note badges, TOUCH / HOLD / WAV audition controls) with the Dual Filter Refraction canvas at top right (live 48-band output spectrum overlaid with analytical Filter 1, Filter 2, and Composite response curves and draggable orbs).",
    "Below the filter display sit the interactive ADAA1 Shaper card (exact static transfer curve with CLN / QRT / CUB / WRP / SIN mode selectors and Drive × Filter FM drag) and the Stereo Bloom monitor (live M/S Lissajous vectorscope, 12-voice crystal lattice, and stereo correlation bar).",
    "Below the stage sit six station tabs (OSC A, OSC B, FILTER 1, FILTER 2, ENV, SPACE) beside the draggable modulation source strip (M1–M4, FEnv, MEnv, Vel, Key, Whl, AT, Sld, Matrix). Drag any source onto a control to route it, or click a station to open its deck page above the eight-macro bar.",
  ],
  pages: [
    {
      title: "Osc A (Wavetable & Unison)",
      body: [
        "Use BANK to switch between Original and Contrast. Each of the 16 families has a different wavetable in each bank. The ribbon marks Contrast with II. The bank is saved in presets and sessions, while Wavetable automation selects the same family in either bank.",
        "Choose from 16 band-limited mip-mapped wavetables per bank (Analog Pure, Crystal Glass, Tine Electric, Hollow Organ, Formant Choir, Brass Horn, Resonant Sweep, Digital Glaze, Pluck String, Metallic Bell, Sync Edge, Woody Reed, Sub Fold, Pulse Lush, Transwave Air, and Liquid Metal), each holding 16 frames of 1024 samples with smooth linear morphing.",
        "MODIFIER reshapes phase or amplitude in Clean, PhaseBend, HardSync, WaveWrap, EdgeXOR, or Tilt mode, controlled by WARP. UNISON stacks 1, 2, 3, or 5 detuned strands with equal-power stereo panning that holds exact 0 dB center unity.",
      ],
      sections: ["Oscillators"],
    },
    {
      title: "Osc B (Thru-Zero FM, Ring Mod & Strike)",
      body: [
        "Oscillator B supplies Sine, Triangle, Saw, Pulse, Soft Bell, Formant, Feedback, or Super 3 waveforms tuned either in musical harmonic ratios (0.5× to 8×) or free semitones plus fine detune. Its output drives pitch-stable thru-zero linear FM on Oscillator A, balanced ring modulation, and direct mix.",
        "STRIKE adds a velocity-scaled onset exciter (Tine, Mallet, Pluck, Breath, Bow, or LFSR Air) with independent Tone and Decay controls for realistic mechanical hammer attacks, mallet strikes, or airy chiff. LFSR Air sustains and ignores Decay.",
      ],
      sections: ["Oscillators"],
    },
    {
      title: "Filter 1, Shaper & Filter 2",
      body: [
        "Both filters offer ten nonlinear topologies whose small-signal transfer functions match their analytical UI curves within 0.05 dB: Sine LP 24, Comp LP 24, Edge LP 24, Morph 12 (continuous LP–Notch–HP), Diode 18, Phase Warp (6-stage resonant allpass), Comb+, Comb−, BP 24, and HP 24 (plus Bypass on Filter 2).",
        "ROUTING links the two filters in Series, Parallel, Split (Osc A through Filter 1, Osc B + Strike through Filter 2), or Cross-FB. Between or around them sits the five-mode ADAA1 Shaper (Clean, Quartic, Cubic, WaveWrap, SineClip) alongside audio-rate Filter 1 FM and a clean pitch-locked sub oscillator.",
      ],
      sections: ["Filters"],
    },
    {
      title: "Envelopes & Voicing",
      body: [
        `The left column holds Nitride’s standard voicing controls: VOICE (Poly, Mono, Legato), PORTAMENTO (Always or Legato), BEND range up to ±48 semitones with per-voice MPE, OCTAVE, and per-voice HIIR oversampling QUALITY (1×, 2×, 4×). ${ON_RENDER} ${MICROTUNING}`,
        MPE_PLAY,
        "The centre arranges three side-by-side interactive ADSR graphs (Amp, Filter, and Mod) above the live Glide curve, with compact precision tapes and velocity sensitivity on the right.",
      ],
      sections: ["Envelopes", "Voicing"],
    },
    {
      title: "Space & Output",
      body: [
        "Crystal Space chains a 3-phase Symphonic Ensemble chorus, a 6-stage Stereo Phaser with bipolar feedback, and an 8-tap Hadamard Crystal Echo featuring tempo sync or free milliseconds, continuous diffusion, and feedback damping.",
        "Output provides clean smoothed gain staging, an optional linked soft-ceiling safety limiter with real-time gain-reduction metering, and Stage Touch Play toggling.",
      ],
      sections: ["Space", "Setup", "Macros"],
    },
    {
      title: "Motion and the Matrix",
      body: [
        "Four Motion lanes (Mod 1 to Mod 4) offer stock waveforms, drawable Bezier curves, tempo-synced or free timing, Follow ratio linking, and a shared shape library.",
        "The 48-slot modulation matrix routes Mod 1–4, Filter Env, Mod Env, Velocity, Key, Pitch Bend, Mod Wheel, Aftertouch, MPE Slide, Voice Rnd (a value of its own for each voice), and all eight macros to any continuous destination, each with its own response curve and optional via scaling source.",
      ],
      sections: ["Motion", "Mod 1", "Mod 2", "Mod 3", "Mod 4"],
    },
  ],
  parameters: {
    "macro{n}":
      "The first eight host parameters so hardware controllers map all eight performance macros on Bank 1.",
    oscAPos:
      "Scans smoothly across all 16 band-limited frames in the active wavetable.",
    oscAWarp:
      "Controls the depth and polarity of the selected phase or amplitude modifier on Oscillator A.",
    oscBFmAmt:
      "Pitch-stable thru-zero linear FM depth from Oscillator B into Oscillator A; reverses carrier phase smoothly through zero.",
    filt1FmAmt:
      "Audio-rate exponential cutoff modulation of Filter 1 driven directly by Oscillator B.",
    filtGainComp:
      "Engages bass-preserving resonance compensation on the 4-pole and 3-pole ladder models.",
    touchPlay:
      "Starts off, so a drag on the ribbon moves the sound without adding a note; TOUCH OFF on the stage turns it on.",
    quality:
      "Per-voice HIIR polyphase oversampling (1×, 2×, or 4×); presets, Undo, and A/B leave it untouched.",
    "mod{n}Speed":
      "Tempo multiplier on each Motion lane. You can automate Speed on all four lanes.",
  },
};

export default manual;
