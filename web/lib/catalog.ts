import studio from "../../studio.json" with { type: "json" };

export type Platform = "macos" | "windows" | "linux";
export type ProductFamily = "instrument" | "effect" | "midi";
export type SculptureFormId =
  | "monoliths"
  | "prisms"
  | "rings"
  | "tube"
  | "helix"
  | "membrane"
  | "strata"
  | "piston"
  | "lattice"
  | "knot"
  | "wavetable"
  | "geodesic"
  | "triad"
  | "dipole"
  | "panels"
  | "iris"
  | "spools"
  | "horizon"
  | "pendulum"
  | "voronoi"
  | "octahedron"
  | "vortex"
  | "caliper"
  | "chladni";

export type ProductSlug = keyof typeof studio.products;

export interface StudioProductMeta {
  name: string;
  artifacts: string;
  bundle: string;
  manufacturerCode: string;
  pluginCode: string;
  license: string;
  tier: string;
  price?: number;
  firstEdition?: number;
}

export interface ProductDetail {
  kind: string;
  hue: number;
  bpm: number;
  form: SculptureFormId;
  tagline: string;
  learnHref?: string;
  alt: string;
  body: string;
  features: readonly (readonly [string, string])[];
  credits: string;
}

interface ProductBase extends ProductDetail {
  slug: ProductSlug;
  family: ProductFamily;
  name: string;
  artifacts: string;
  bundle: string;
  manufacturerCode: string;
  pluginCode: string;
  license: string;
}

export interface FreeProduct extends ProductBase {
  tier: "free";
}

export interface PaidProduct extends ProductBase {
  tier: "paid";
  price: number;
  firstEdition: number;
}

export type Product = FreeProduct | PaidProduct;

export interface SculptureForm {
  id: SculptureFormId;
  label: string;
  product: ProductSlug;
}

export interface FieldGuideChapter {
  num: string;
  slug: string;
  href: string | null;
  status: string;
  live: boolean;
  hue: number;
  title: string;
  summary: string;
  topics: readonly string[];
}

// The studio's places outside this site besides its repository: set each in STUDIO below once it
// exists. They live here, not in studio.json, because a change to studio.json rebuilds every plug-in.
export interface StudioProfiles {
  youtube?: string;
  discussions?: string;
}

export interface StudioProfile {
  name: string;
  href: string;
}

export const STUDIO: typeof studio & StudioProfiles = { ...studio };

// What the footer links and the structured data's sameAs lists: only the places whose URL is set.
export const studioProfiles = ({
  youtube,
  discussions,
}: StudioProfiles = STUDIO): StudioProfile[] => {
  const profiles: StudioProfile[] = [];
  if (youtube !== undefined && youtube.length > 0) {
    profiles.push({ href: youtube, name: "YouTube" });
  }
  if (discussions !== undefined && discussions.length > 0) {
    profiles.push({ href: discussions, name: "Discussions" });
  }
  return profiles;
};

const { linux, windows } = studio.platforms;

// What a download button names: Linux is only the distributions the release is tested on.
export const PLATFORMS: Record<Platform, string> = {
  macos: "macOS",
  windows: `Windows ${windows.architectures.join("/")}`,
  linux: `${linux.runsOn.map((d) => d.name.replace(/ LTS$/u, "")).join(", ")} ${linux.architectures.join("/")}`,
};

const PRODUCT_DETAILS: Record<ProductSlug, ProductDetail> = {
  "livecut-redux": {
    kind: "Beat slicer",
    hue: 43,
    bpm: 168,
    form: "monoliths",
    tagline:
      "Re-edits a live break into jungle cuts, in time with your host’s bars.",
    alt: "Livecut Redux 2.1’s stage drawing the phrase as it is cut: each block and cut as long as it lasts and as tall as its gain, threaded to the slice it replays in the input lane, the playhead on the host’s beat and the rest of the phrase forecast ahead, with its eight macros",
    body: "Cut a live break into phrases the way a jungle producer re-edits one: blocks of cuts repeated, rolled and stuttered in time with the host’s bars by six cutting procedures. Crush, filter, drive, ring or tape-stop the cuts, keep the low end mono beneath them with Sub Anchor, and drag the last whole phrase out as a WAV.",
    features: [
      [
        "Six procedures, Always or Held",
        "CutProc11, WarpCut and SQPusher from Nick Collins’ BBCut, with Bounce, Rush and Loops, each on its own page. Play Always cuts while the host plays; Held cuts while Cut is held on the stage, by a MIDI note or from a host parameter, and lets go on the next beat or bar.",
      ],
      [
        "The phrase as it is cut",
        "The stage draws every block and cut as long as it lasts and as tall as its gain, threaded to the slice of input it replays, with the playhead on the host’s beat and the rest of the phrase forecast by the engine’s own planner, exact while nothing changes. Truth tests hold the forecast to the engine’s plan and every cut boundary to the sample through loops, scrubbing and tempo changes.",
      ],
      [
        "Macros, Motion and a 16-route matrix",
        "Eight macros written for each preset, two Motion modulators in note values that can restart with each phrase, and the Phrase and Random sources (where a block starts in its phrase; a level drawn per phrase, the same every pass), each route with its own response curve. Every block of cuts reads its routes at its own place in the phrase, as the forecast reads them.",
      ],
    ],
    credits:
      "Includes 32 factory presets with eight macros each, Undo/Redo and A/B compare. A modern Visage port of Remy Muller’s Livecut, based on Nick Collins’ BBCut.",
  },
  "tract-form": {
    kind: "Bass synthesizer",
    hue: 194,
    bpm: 172,
    form: "prisms",
    tagline:
      "Rolling bass and physical vocal tract over a phase-locked mono sub.",
    alt: "Tract Form 3.0’s Hero 2D Vocal Field over a live 10-section physical vocal-tract silhouette, station strip, dual ADSR playability and eight macros",
    body: "Deep, playable bass voices — Saw, Glottal, Tri, Pulse, Sine, Soft PD, seven-saw Hyper and Formant with organic drift — shaped by snappy Amp and Filter/Tract ADSR envelopes, a zero-hollowing 10-section physical vocal tract with an expressive 2D X/Y field, warm anti-aliased saturation, keytracked Hz dual filters and a Dimension stereo chorus over a phase-locked mono sub.",
    features: [
      [
        "Physical vocal tract & Hero X/Y field",
        "Three zero-hollowing acoustic modes — 10-section Kelly-Lochbaum Tube, cascaded all-pole Formant, and polar Cavity — locked strictly flat at sub bass and swept expressively from the 2D stage pad.",
      ],
      [
        "Playable dual envelopes, Dual Hz Filter & Dimension chorus",
        "Dedicated Amp ADSR and Env 2 Filter/Tract ADSR, sixteen-model keytracked Hz dual filters in Serial, Parallel, Inter-Fold or Split, Dimension stereo chorus strictly above the Mono Below crossover, and a 48-slot Via-scaled modulation matrix.",
      ],
      [
        "Fused or split sub & 16× WAV bounce",
        "Blend smoothly from cohesive fused basslines to isolated split-sub Reeses, render four bars offline at 16× oversampling to WAV, with 64-step Undo/Redo and A/B compare.",
      ],
    ],
    credits:
      "Includes 58 factory presets across Rollers, Classic, Vocal, Reese, Sub and Pluck & Stab, eight macros, Undo/Redo and A/B compare.",
  },
  "pole-field": {
    kind: "Morphing filterbank",
    hue: 318,
    bpm: 172,
    form: "rings",
    tagline:
      "Fourteen poles and zeros you drag through a cube while the filter redraws.",
    learnHref: "/learn/pole-field",
    alt: "Pole Field’s morph cube with its playing point, the 14-pole response with the sub split, the z-plane’s poles and zeros, the stations and the Morph page’s corner tiles",
    body: "Drag through a 3D cube of fourteen poles and fourteen zeros and watch them move on the z-plane while the response you hear redraws. Twelve cubes with log-polar interpolation, audio-rate FM, an envelope follower, inter-stage ADAA2 drive, a mono Sub Lock and Burg LPC imprinting.",
    features: [
      [
        "The morph cube is the control",
        "Drag X and Y across the cube and Z through its depth: the response, its phase and the poles and zeros are drawn from the engine’s own formulas as you move. Seven TPT sections in Serial, Hybrid or Parallel across eleven curated cubes and the Imprint Cube, in Stereo, Mid or Side.",
      ],
      [
        "Drive, Sub Lock and level",
        "Tube, Clip, Fold, West Fold, Sine and more before, between or after the filter stages with 2×/4×/8× HIIR oversampling, a mono LR4 Sub Lock turned by Fit, look-ahead limiting, input and output meters and the latency shown.",
      ],
      [
        "Imprint, Motion and macros",
        "Stamp the 14th-order Burg LPC resonances of a WAV, or of what just came in, into a corner of the Imprint Cube. Four Motion modulators, the envelope follower, MIDI key, bend, CC1, CC74 and aftertouch, and eight macros per preset move anything through a 32-route matrix, each route with its own curve.",
      ],
    ],
    credits:
      "Includes 50 factory presets with eight macros each, Undo/Redo and A/B compare.",
  },
  cutline: {
    kind: "Drum machine, sequencer & MIDI slicer",
    hue: 262,
    bpm: 172,
    form: "tube",
    tagline: "An eight-lane drum machine whose grid is exactly what plays.",
    alt: "Cutline’s eight-lane drum grid, each hit drawn where and how hard it plays, over scenes A to D, the phrase strip and the Groove page’s Density ladder",
    body: "Draw a beat across eight lanes in three layers and the grid is what plays: every hit sits at its real, swung time and its real velocity, locked to the host’s bars. Each lane plays a drum Cutline synthesises itself, and the same beat goes out as MIDI to any drum instrument. Bring layers in with Density, switch four scenes, and hold the PLAY pad to repeat, roll or drop parts without losing your place. MIDI Slicer plays held chords and captured clips through a gate.",
    features: [
      [
        "The grid is what plays",
        "Core, Groove and Detail hits drawn at their real time and velocity, with Swing, nudges, pockets, ratchets and flams. Density brings the layers in, nothing is random, and fills are drawn and off by default.",
      ],
      [
        "A drum synth on every lane",
        "Five engines (Oscillator, Resonator, Noise, Metal and Clap) through a bus with a filter, Drive, Glue and Pump. Each hit is drawn as it sounds, and New kit draws a fresh kit at the same level.",
      ],
      [
        "PLAY, macros and Motion",
        "Hold Repeat, Roll, Density, Rate, Drop or Fill, locked to the grid, from the mouse, the keyboard or MIDI. Eight macros per preset, two Motion shapes and a 32-route matrix reach the groove and the kit, and the clip drags out as MIDI or WAV.",
      ],
    ],
    credits:
      "Includes 88 patterns, 17 fills and 56 factory presets with eight macros each.",
  },

  "torus-glide": {
    kind: "Pitch-manifold synth",
    hue: 198,
    bpm: 172,
    form: "helix",
    tagline:
      "Endless Shepard-Risset spirals and chord bends, locked to the bar.",
    alt: "Torus Glide’s pitch-manifold stage: Shepard-Risset partials climbing under the bell, five chord ribbons bending through scenes A–D, six XY performance worlds, the bell and chord pages, and eight macros",
    body: "Unify bar-locked Shepard-Risset bass spirals, programmable non-pop polyphonic chord bends and hybrid Möbius endless chord glides in one engine. Lock a mono Sub-Anchor beneath 7-octave spirals, bend five voices smoothly through Scale and Just-Intonation Gravity Wells, or stream live MPE.",
    features: [
      [
        "Spiral, Copedent & Möbius modes",
        "Glide 7-octave bar-locked Shepard-Risset bass and chord spirals with constant-RMS Hann² normalization, program 4-scene dark voicings with Tymoczko Auto-Lead, Pedal-Steel stagger and Scale/JI Gravity Wells, or fuse both into Möbius infinite chord glides.",
      ],
      [
        "Neuro Notch, Sub-Anchor & Stereo Space",
        "Seven timbres (Reese Saw, Pure Sine, Formant Choir, Wavefold FM, Pulse Sub, Glass Bell, Super Organ) feeding an LR4 mono Sub-Anchor with harmonic warmth, HIIR oversampled ADAA2 shaping through eleven shapers, an eight-mode filter (LP 12, LP 24, Bandpass, Neuro Notch, Post-P1, Stagger 5, FreqShift, VariSlope) and an upper-band Hadamard halo.",
      ],
      [
        "Live chord capture, MPE & Drag exports",
        "Hold any MIDI chord and click Cap A–D to capture voicings live, switch scenes via C0–D#0 keyswitches, stream MPE Lower Zone (±48 st), or drag 8× bar-locked .wav loops and 960-PPQ .mid clips straight into your DAW.",
      ],
    ],
    credits:
      "Includes 36 factory presets, eight macros, four Motion modulators, a 32-slot Mod Matrix, Undo/Redo and A/B compare.",
  },
  "strike-body": {
    kind: "Percussion synth",
    hue: 350,
    bpm: 172,
    form: "membrane",
    tagline:
      "Phase-locked snares, claps, rims and toms from a modal drum model.",
    alt: "Strike Body’s hit anatomy: the measured hit as a glowing heat map with the body’s falling pitch, the shell’s modes and the wire’s band drawn on it, the first 12 ms lined up in lanes, audition pads and eight macros",
    body: "Synthesize phase-locked neuro snares, claps, rims, metallic anvils and chromatic toms from three coupled layers: a pitch-dropping Body, a 24-mode nonlinear tensioned Modal Shell, and transient-ducked Wire & Click.",
    features: [
      [
        "Hit anatomy & sample-accurate alignment",
        "See the hit as the engine renders it: each layer’s energy over time and frequency, with the body’s falling pitch, the shell’s modes and the wire’s band drawn on it and dragged directly. Line the layers up over the first 12 ms by hand, or let Auto-Align do it.",
      ],
      [
        "24-Mode Nonlinear Shell & 6 Mallet Exciters",
        "Strike six physical geometries (Snare Shell, Kirchhoff Plate, Drumhead, Metallic Bar, Hollow Pipe, Glass Bell) with six mallets (Wood Stick, Hard Felt, Metal Hammer, Rim Flam, Skin Thump, Laser Snap), each mode as loud as where the strike lands.",
      ],
      [
        "16-Stage Disperser, Modulation Matrix & Drag .wav",
        "Shape transients with a flat-magnitude 16-stage series all-pass Disperser, Tone Scoop, stereo Studio Room and oversampled ADAA2 clipping. Route envelopes, an LFO, velocity and eight macros to 40 destinations, each with its own response curve, and drag the hit out as a one-shot .wav.",
      ],
    ],
    credits:
      "Includes 50 factory presets, five Starting Points, Mutate, Undo/Redo and A/B compare.",
  },
  lineage: {
    kind: "Resampling bass synth",
    hue: 166,
    bpm: 172,
    form: "strata",
    tagline: "Reese basses you print, stack and replay as stereo generations.",
    alt: "Lineage 2.0’s five live XY performance worlds and Gen-3 Strata resampling deck above eight interactive DSP curve pages, 32-slot modulation matrix, and eight-macro performance bar",
    body: "Sculpt analog, Saw Stack, Formant Grain, sync and TZFM Reese basses, then print and stack them non-destructively into a mipmapped Strata resampler without leaving the synth. Play polyphonic Gen-3 layers chromatically—forward, reversed, scrubbed or granular-frozen—through Re-Sculpt or an LR4 crossover while a phase-locked mono sub anchors the lowest note.",
    features: [
      [
        "Non-destructive Gen-3 Strata resampler & Freeze",
        "Print 1–4 bar loops in-plugin, stack up to four generations with instant step-back, scrub or dual-Hann Freeze windows with click-free equal-power crossfades and 4-level anti-aliased mipmaps, route Parallel or live Re-Sculpt across a tunable 140–2400 Hz crossover, or drop in WAV/AIFF/FLAC stems with YIN pitch detection and Lanczos resampling.",
      ],
      [
        "8 Reese & digital cores, dual filters & 14 drives",
        "Drive Analog Reese, Saw Stack, Formant Grain, Pulse, Soft/Hard Sync, TZFM and Sub Fold through 9 Filter 1 modes (Post-P1, VariSlope, Stagger 5, Formant, Comb, Bode FreqShift), 14 oversampled drives (ADAA2 shapers, pedal drives, and key-tracked Key Crush), 12-pole stereo Phaser, 6-stage allpass dispersion and 4-voice polyphonic sub lock.",
      ],
      [
        "Five XY worlds, 6 modulators & 32-slot Mod Matrix",
        "Perform across five reactive GPU XY worlds (Sculpt, Reese, Strata, Disperse, Abyss) above eight live DSP curve pages, patch 20 sources including eight macros across 32 matrix slots with per-route response curves and musical-time swung modulators, backed by Undo/Redo, A/B compare and drag-out WAV export.",
      ],
    ],
    credits:
      "Includes 40 factory presets, eight macros, a visual 32-slot Mod Matrix, Undo/Redo and A/B compare.",
  },
  datum: {
    kind: "Neuro kick synth",
    hue: 130,
    bpm: 172,
    form: "piston",
    tagline: "Kicks synthesized from pure DSP and lined up against your sub.",
    alt: "Datum’s hit anatomy: the measured kick as a glowing heat map with its pitch sweep and partials drawn on it, Sub-Link lining the kick up against the sidechain bass, audition pads and eight macros",
    body: "Synthesize phase-locked neurofunk, Twin-T, and modal membrane kicks from pure DSP before any FX chain. Sculpt analytical pitch and amplitude splines with Zero-X tail snap, balance Sub/Body/Click without crossover phase smear, align directly against a live sidechain sub-bass with Sub-Link, and compose 4-slot A/B/C/D grooves.",
    features: [
      [
        "Four sample-free pure-DSP cores & analytical splines",
        "Switch between analytical Sine, nonlinear discrete Twin-T bridged-T, 6-partial Harmonic with Schroeder/Peak-Min crest optimization, and Berger tension Membrane + Helmholtz Cavity — driven by Gauss-Legendre phase-integrated splines and terminal Zero-X snap.",
      ],
      [
        "Phase-native 3-band sculpting & Sub-Link alignment",
        "Balance Sub, Body, and Click without crossover smear, saturate through 4×/8×/16× HIIR ADAA2 shapers with analytical DC cancellation and zero-phase Box-Cut, rotate phase with an Orchard allpass rotator, or one-click Match Phase and Tune Root against a live sidechain bass bus.",
      ],
      [
        "4-slot Kit Composer, Ref Sub & Sample-0 Drag exports",
        "Build Main, Ghost, Double and Sub kit variations across a 16/32-step velocity and ratchet sequencer with a built-in Reference Sub-Bass, or drag 16× sample-0 key-tagged .wav bounces and 960-PPQ .mid grooves straight into your DAW.",
      ],
    ],
    credits:
      "Includes 36 factory presets, 4-slot Kit Composer, Sub-Link sidechain alignment, Undo/Redo and A/B compare.",
  },
  "prism-vein": {
    kind: "Chord resonator & spectral colour",
    hue: 212,
    bpm: 172,
    form: "lattice",
    tagline:
      "Rings any sound in a chord: resonators, combs, a vocoder and a freeze.",
    alt: "Prism Vein colouring a reese: the output’s spectrum as a heat map with every chord note’s partials drawn as coloured veins and named at the right, the chord it pulls toward on a keyboard above its four progression slots, eight stations from Colour to Output, the Lattice page’s response and ring curves with their handles, and eight macros along the bottom",
    body: "Ring any sound in a chord. Prism Vein runs drums, reeses and growls through four engines tuned to the chord you pick or play: a Lattice of resonators on every partial, Combs that growl inside their loops, a Vocoder that sings the input on a chord bank or your sidechain, and a Freeze that holds it as a cloud on the chord’s exact partials. The sub stays mono and untouched beneath, and a Bark tame keeps the top smooth.",
    features: [
      [
        "Four engines, in tune to the cent",
        "Lattice resonators that ring exactly as long as Decay says, waveguide Combs with drive inside the loop, a Vocoder of up to 40 bands on saw, pulse, noise or sidechain carriers, and Freeze sung on the chord’s exact partials: every voice within 2 cents, every engine aligned to the same latency so switching never moves the sound.",
      ],
      [
        "Chords that move with the bar",
        "Four chord slots step every half, one, two or four bars, or follow the MIDI chord you hold. Pick Equal, Just or Neuro tuning, detune and glide the voices, Spin each partial around the stereo field, and make the colour talk through A, E, I, O and U formants.",
      ],
      [
        "Mix-safe, and modulation everywhere",
        "Sub Lock keeps everything below it mono and in phase on an LR4 split, the Shield passes hits through dry, a 24-band Bark tame cuts what stands out and a level matcher holds Color’s loudness. Eight macros per preset, four Motion modulators and a 32-route matrix with a response curve on every route.",
      ],
    ],
    credits:
      "Includes 50 factory presets with eight macros each, a built-in audition loop, Undo/Redo and A/B compare.",
  },
  ligature: {
    kind: "MIDI chord & bridge generator",
    hue: 295,
    bpm: 122,
    form: "knot",
    tagline:
      "Writes chords, bass, melody and arps, with bridges that change key.",
    alt: "Ligature playing its Verse: the song strip of a Verse and a Chorus joined by a backdoor bridge, over the Verse’s harmony lane (chord names, Roman numerals, function words and the tension line) and piano rolls for melody, chords, arp and bass drawn as the MIDI they send, with the Lift and Bounce macros raising the melody and chords an octave and shortening the bass, the chord’s neighbourhood of in-key, borrowed and outside chords below, and eight macros along the bottom",
    body: "Write up to four sections, each with its own key, length and chord progression, joined in a ring by short bridges that modulate between their keys. Ligature generates chords, bass, melody and arp parts, then lets you launch sections and fire bridges like clips, locked to your DAW’s transport and timed backwards so the next section lands on the grid.",
    features: [
      [
        "Eight bridge routes & a theory lens",
        "Modulate through common-tone, pivot-chord, backdoor, ii-V, Neapolitan, diminished-pivot, hexatonic-pole or stutter-slam bridges, and read every chord by its Roman numeral, a Home/Away/Pull/Colour function word, the tension line and a neighbourhood ring of in-key, borrowed and outside substitutes.",
      ],
      [
        "Four generated parts you see and play",
        "Shape chords, bass, a melody motif and an arp by style, density, register and rate, then Nudge, Twist or Rewrite them, pin notes or draw the melody’s contour. Every note on screen is the MIDI it sends, moved live by velocity, length, octave, strum and swing, eight macros, two Motion shapes and a sixteen-route matrix.",
      ],
      [
        "Live launching, followers & Drag MIDI",
        "Launch sections onto a Bar, 2-bar or Phrase grid (a late launch squeezes the bridge to fit) or Hold a bridge’s first bar to build, play the section key’s own chords on white keys C4–B5, give each part its own track with follower instances, and drag a section, the whole song or your last performance out as MIDI.",
      ],
    ],
    credits:
      "Includes 44 factory songs from pop and garage to DnB and ambient, each with its own eight macros, a Studio audition sound built on Torus Glide, Lineage, Strike Body and Datum, Undo/Redo and A/B compare.",
  },
  valence: {
    kind: "Virtual-analog & wavetable synth",
    hue: 12,
    bpm: 128,
    form: "wavetable",
    tagline:
      "A sixteen-voice Saw Stack and wavetable synth with dual driven filters.",
    alt: "Valence 2.0’s dual-oscillator Saw Stack and User WAV engine, dual morphing Post-P1/FreqShift/VariSlope filters, 16-mode saturation and pedal drive stage, visual 16-slot Mod Matrix and studio FX rack",
    body: "Sixteen-voice virtual-analog, Saw Stack, formant and FFT wavetable synthesizer built for modern bass weight and stereo breadth. Drive dual filters with Post-Pole-1 ladder asymmetry, elliptic Hilbert Bode frequency shifting and continuous 6–36 dB/oct VariSlope through 14 ADAA2 shapers and pedal drives, an interactive 16-slot Mod Matrix, drag-and-drop User WAV resynthesis and a locked LR4 mono sub.",
    features: [
      [
        "Saw Stack, 16 IFFT wavetables & User WAV",
        "Layer 9-saw Saw Stack, Classic VA, Formant, WavePWM, Grain Complex, TZFM or 16 mipmapped IFFT wavetables—plus drag-and-drop mono WAV/AIFF/FLAC FFT resynthesis—with full-voice stereo unison and quadrature LFO phase spread.",
      ],
      [
        "Dual filters, Bode FreqShift & 16-mode saturation",
        "Route Post-Pole-1 asymmetric ladder, 5-pole Staggered Filter, elliptic Hilbert FreqShift and continuous VariSlope in Serial 4, Serial 6, Parallel or Split with nine ADAA2 shapers, five ADAA2 pedal drives, and the Bit/Rate and key-tracked Key Crush rate reducers.",
      ],
      [
        "Visual 16-slot Mod Matrix, 12-pole Phaser & Tape Delay",
        "Patch 17 modulation sources, eight macros among them, to 51 destinations in a 16-slot matrix beside drawable LFO shapes from 32 bars to 1/32 with swing and a stepped Speed that stays in sync, each route with its own response curve, then finish through 8-mode Character, 12-pole Phaser, Chorus, Tape Doppler Delay, Hadamard FDN Reverb and look-ahead safety limiting.",
      ],
    ],
    credits:
      "Includes 72 factory presets, eight macros, a visual 16-slot Mod Matrix, drag-and-drop User WAV resynthesis, Undo/Redo and A/B compare.",
  },
  continuum: {
    kind: "Phase-locked partial mover & resolving echo FX",
    hue: 82,
    bpm: 172,
    form: "geodesic",
    tagline:
      "Glides every partial into the harmony you choose, without smearing the sound.",
    alt: "Continuum’s citrine-gold Field: the spectrum coming in and going out on one frequency axis, the target’s tones as blue lines and every moved partial drawn as an arc to the tone it heads for, over a keyboard of the target’s notes, with the Glide, Target, Echo and Output stations below and eight macros along the bottom",
    body: "Retune a chord, a vocal, a pad or a whole mix by moving its partials instead of its waveform. Continuum finds every peak in an 85 ms window, pairs it with the nearest tones of a target by 1-D optimal transport and moves its main lobe whole, phases and all, so notes glide into a chord, a scale, a harmonic series or another track’s notes while breath, noise and drum hits stay exactly where they were.",
    features: [
      [
        "Phase-locked partial mover",
        "Peaks picked above the local spectrum (Focus), paired to the target by the monotone 1-D optimal-transport coupling, and moved as whole main lobes with Laroche–Dolson phase rotation, so onsets land within a millisecond and nothing goes phasey. Morph, Glide, Reach, Shift, Stretch, Formant and Detune shape the move; Hold freezes the partials while the rest plays on.",
      ],
      [
        "Targets you choose, play or borrow",
        "Twenty-two note sets, from fifths and triads to modes and scales, on any root, the harmonic series of one note with an Odd control for hollow reeds, the chord your MIDI track holds, or the partials of another track through the sidechain. Texture sets how much of the untuned sound passes; a Low Guard keeps the kick and bass unmoved.",
      ],
      [
        "Stack: one line becomes a chord",
        "Every partial is sung again at the target’s tones a voicing names, a triad, an open fifth, a seventh, octaves, a sus or a wide spread, the partial and its voices sharing its energy so the level holds. Spread pans the voices apart, Bloom glides each one up out of the partial, Strum brings them in one after another, Drift lets each wander a few cents and Shade darkens them by their interval.",
      ],
      [
        "An echo that resolves, and 32-slot modulation",
        "Every repeat goes back through the mover: Resolve pulls it further into the harmony, Climb steps it by an interval, Echo Tilt darkens or thins it without a pass ever getting louder, with Ping-Pong and Duck. Four Motion modulators, Env, Key, Bend, Wheel, Pressure and eight macros patch any continuous value through a 32-slot matrix with a response curve and a Via source on every route.",
      ],
    ],
    credits:
      "Includes 45 factory presets, eight bespoke macros per preset, four built-in audition loops, Undo/Redo and A/B compare.",
  },
  bench: {
    kind: "3-way STN & multiband modular FX workstation",
    hue: 238,
    bpm: 172,
    form: "triad",
    tagline:
      "Splits audio into sines, transients and noise, and patches each one.",
    alt: "Bench’s blueprint-cobalt 3-way structural workbench with live Sines, Transients, and Noise lane spectra, three dual-slot modular racks, interactive 3-Way Fuzzy STN raised-cosine mask display, compact engraved tapes, six unified Motion modulators, and eight bespoke macros",
    body: "Decompose any audio into Sines, Transients, and Noise—or 3-Band LR4, Mid/Side + Sub, or Parallel—at exact phase-coherent unity reconstruction, route each lane through two oversampled modular slots including a Drawable Poly-ADAA2 LUT lab, and cross-patch lanes with live envelope followers and guarded ring feedback.",
    features: [
      [
        "4 Phase-Coherent Splitters with Exact Unity Reconstruction",
        "Split incoming stereo audio via 3-Way Fuzzy STN raised-cosine masks (mS + mT + mN = 1.000, < -105 dB broadband unity null), exact bilinear 3-Band LR4 crossovers, Mid/Side + Sub, or normalized 3-bus Parallel—all sharing constant latency, matched HIIR 1×/2×/4× lane and dry oversampling, and phase-matched allpass dry alignment so Mix=50% never comb-filters.",
      ],
      [
        "12 Real-Time Modular FX & Drawable Poly-ADAA2 LUT Lab",
        "Load two serial slots per lane from eleven zero-allocation processors: Drawable LUT-ADAA2 waveshaper (256-bin piecewise-linear closed-form F1/F2 antiderivatives compiled from any user-drawn curve), Audio-Rate Loopback Self-PM, Schumann PLL Chaos Harmonizer, SAV Nonlinear Modal Collision Rattle, 14-Pole Z-Plane Morphing Filterbank, Post-Pole-1 Ladder / Staggered 5-Band Talking Filter, Pedal Drive + West Coast Folder, 16-Stage Exact-Unity Allpass Transient Chirp, Bode Elliptic Hilbert Shifter, key-tracked Key Crush, and 12-Pole Phaser.",
      ],
      [
        "Cross-Lane Ring Feedback, Master Bus & 32-Slot MapCurve Matrix",
        "Feed lanes around a soft-limited DC-blocked ring (C → A → B → C), lock low-end energy with a bilinear LR4 Mono Sub Shield, finish through a TPT SVF, 1 kHz-pivoted bilinear Tilt EQ, and 4× lookahead true-peak limiter, and modulate any parameter from six Motion shapes, three live per-lane envelopes (Env A/B/C), Centroid, Flux, MIDI expression, and eight bespoke macros.",
      ],
    ],
    credits:
      "Includes 36 factory presets, eight bespoke macros per preset, drawable Poly-ADAA2 LUT persistence, built-in audition loops, WAV drag-out export, Undo/Redo and A/B compare.",
  },
  conduit: {
    kind: "Cross-track acoustic force-field & 0° sub phase lock",
    hue: 148,
    bpm: 136,
    form: "dipole",
    tagline:
      "Parts colliding mixes in stereo, locks sub phase to 0°, and links tracks over Peer Bus.",
    alt: "Conduit’s magnetic-emerald cross-track acoustic force-field interface showing the live 24-band Bark Mix Radar with Main vs Key collision overlay, symmetric Stereo-Azimuth Spectral Parting halos, circular 0-degree Kick-Sub Polar Phase Radar, 4-bus Peer Field Bus matrix, exact analytical station graphs, and eight bespoke macros",
    body: "Make competing tracks physically part around each other in 3D acoustic space instead of pumping. Conduit couples a 24-band Bark spectral collision field, energy-conserving quadrature Stereo-Azimuth Spectral Parting, a zero-ripple 4+4 elliptic Hilbert 0° Adaptive Kick–Sub Phase Servo, Sympathetic Magnet attraction, 3-way fuzzy STN weighting, and a lock-free 4-bus in-process Peer Field Bus.",
    features: [
      [
        "24-Band Bark Force-Field & Stereo-Azimuth Spectral Parting",
        "Sweep continuously from surgical Repel (-100%) to Sympathetic Magnet Attract (+100%) across 24 Parseval-calibrated Bark critical bands. Instead of hollowing pads or synths when a vocal or snare hits, Center Out parting rotates colliding Mid energy cleanly into 90° positive-frequency Hilbert quadrature Side—conserving total L/R loudness while opening a rock-solid center corridor with clean mono collapse.",
      ],
      [
        "0° Adaptive Kick–Sub Phase-Lock Servo & Exact Bilinear LR4 Split",
        "Below a bilinear LR4 sub crossover, a zero-ripple 4+4 Orchard/Bedrosian elliptic Hilbert correlator tracks the incoming Kick–Sub phase offset across 20–400 Hz (< 0.11° quadrature error) and continuously rotates sub phase to 0° constructive summation at exact unity magnitude—holding lock cleanly between kick hits with coherence gating, Mono Sub Shield, and phase-matched dry allpass alignment.",
      ],
      [
        "3-Way Fuzzy STN, Sympathetic Magnet & Lock-Free Peer Field Bus",
        "Weight force-field carving independently across Sines, Transients, and Noise so drums keep their crack while tonal body yields, finish through unity-sum Transient Punch, RMS Body Glue, HIIR 1×/2×/4× ADAA2 Drive, TPT SVF, 1 kHz bilinear Tilt EQ, Delta Listen, and 4× true-peak limiting—and stream audio between tracks over 4 lock-free in-process Peer buses without DAW sidechain cabling.",
      ],
    ],
    credits:
      "Includes 36 factory presets, eight bespoke macros per preset, active stereo/mono sidechain bus, 4-bus lock-free Peer Field Bus, built-in paired audition scenes, WAV drag-out export, Undo/Redo and A/B compare.",
  },
  diptych: {
    kind: "Dual filter with a modulation matrix",
    hue: 106,
    bpm: 172,
    form: "panels",
    tagline:
      "Any two of twenty-three filters in four circuits, moved by a full matrix.",
    alt: "Diptych’s response graph with each filter’s own curve and the whole circuit’s in to out, the circuit diagram with its two plates, the five stations and Filter 1’s page with its model, picture and six values",
    body: "Any two of the studio’s twenty-three filters, wired in series, in parallel, left and right or mid and side, with nothing in front of them but modulation. Drag each filter on the response you hear: every curve is drawn from the engine’s own formulas and measured against it.",
    features: [
      [
        "Twenty-three models, either filter",
        "Clean state-variable shapes, saturating ladders from 6 to 24 dB and a self-oscillating 12 dB Sallen-Key low-pass, variable-slope filters, a Vowel and the five-band Stagger, tuned combs and a frequency shifter. They are the studio’s shared filter primitive: the same code the other products play, each model naming its own controls.",
      ],
      [
        "Four circuits, drawn true",
        "Serial, Parallel, Left/Right and Mid/Side with Balance, Link and Spread. The stage draws each filter alone and the whole circuit in each channel, in magnitude or phase, with the cancellations a parallel pair really makes; tests play sines through the engine and hold the picture to it within 0.05 dB.",
      ],
      [
        "A matrix with via and responses",
        "Four Motion modulators, an envelope follower with a sidechain, MIDI key, bend, wheel, slide and pressure, and eight macros per preset reach any control through 32 routes. Each route has its own response curve and can be scaled by a second source, so the wheel sets how far a sweep goes.",
      ],
    ],
    credits:
      "Includes 33 factory presets with eight macros each, Undo/Redo and A/B compare.",
  },
  aperture: {
    kind: "Playable velvet & shimmer reverb",
    hue: 225,
    bpm: 172,
    form: "iris",
    tagline:
      "Non-exponential Dark Velvet Noise meets an 8×8 Kronecker shimmer chamber.",
    alt: "Aperture non-exponential Dark Velvet Noise and 8x8 Kronecker FDN reverb interface",
    body: "A hybrid playable reverb built from two acoustic worlds: a 128-pulse Dark Velvet Noise chamber that morphs continuously from tight exponential decay to tempo-synced reverse suction swells, and an 8×8 Kronecker Givens FDN with four acoustic geometries, bilinear Jot multiband Decay Tilt, decorrelated quadrature shimmer and a MIDI-playable acoustic Choke door.",
    features: [
      [
        "Non-exponential Dark Velvet Noise",
        "128 stratified boxcar pulses evaluated through a drift-free integer prefix-sum ring and stereo micro-diffuser. Morph Shape from tight room decay through flat gated plates to half-bar tempo-synced suction swells, with rate-independent Darkness sinc rolloff.",
      ],
      [
        "8×8 Kronecker FDN, four geometries & Jot Decay Tilt",
        "Switch smoothly across Chamber, Plate, Cathedral and just-intonation Harmonic delay lattices coupled by norm-preserving Givens scattering. Sculpt low-versus-high RT60 directly with per-line bilinear Jot shelves, Doppler wall inertia, Freeze and decorrelated stereo shimmer bounded by a passive energy tank.",
      ],
      [
        "Playable MIDI Door & club-safe guardrails",
        "Gate or choke tails rhythmically from MIDI clips via the raised-cosine acoustic door, keep low end strictly mono with LR4 Mono Sub Shield, protect crisp drum attacks with pure-wet Transient Shield, and lock Send return levels with session Mix Lock.",
      ],
    ],
    credits:
      "Includes 36 factory presets with eight macros each, a 32-slot via-scaled modulation matrix, Undo/Redo and A/B compare.",
  },
  remanence: {
    kind: "Physical WDF tape & 4-head dub echo",
    hue: 68,
    bpm: 128,
    form: "spools",
    tagline:
      "A tape echo you play: time and feedback in one handle, a spring, a reel under your thumb.",
    alt: "Remanence Jiles-Atherton ferromagnetic WDF magnetic tape machine and 4-head dub echo matrix interface",
    body: "A physical magnetic tape machine and four-head nonlinear dub echo built from a zero-allocation Wave Digital Filter head network coupled to a Jiles–Atherton ferromagnetic hysteresis core. Switch across Ferric, Chrome, Metal and Worn oxide formulations and four tape speeds (3.75 to 30 IPS), use Tape Bus mode for sub-safe dry saturation, or push four fractional Hermite playback heads through Kronecker 4×4 scattering bounded by a passive energy tank.",
    features: [
      [
        "Jiles–Atherton WDF ferromagnetic hysteresis",
        "Solves real-time magnetic remanence and coercivity inside a WDF head inductance and gap capacitance circuit with DC-bias asymmetry, paired with speed-coupled Head Bump and Gap Loss across Ferric, Chrome, Metal and Worn formulations.",
      ],
      [
        "4-head Hermite transport & Kronecker dub loop",
        "Six rhythmic multi-head patterns (1/4, Dotted, Triplet, Golden, Cascade, Wide) with capstan inertia Doppler glide, quadrature wow, flutter and scrape-flutter, in-loop resonant SVF dub filtering, and Single, Ping-Pong, Multi-Tap or orthogonal Kronecker 4×4 feedback stabilized up to 115% and Sound-on-Sound Freeze.",
      ],
      [
        "Echo Field, tape loop & perform pads",
        "Drag one handle through time and Feedback, snapping to note values or free, with ring times drawn behind it and the bloom above 100%; brake the tape loop under your thumb, bend Varispeed with the wheel, and latch or hold Throw, Kick, Reverse, Freeze and Brake.",
      ],
      [
        "Spring, Smear, Loop Shift & Varispeed",
        "A dispersive spring tank you can kick, Smear that blurs each repeat further toward reverb, Loop Shift that climbs or falls each repeat by an interval, Varispeed through an inertial motor, and reversed heads, all playable from macros and MIDI Door.",
      ],
      [
        "Tape Bus mode, Sub Anchor & playable MIDI Door",
        "Run the WDF head directly on dry buses with Tape Bus mode, keep low end strictly mono and clear of echo mud with an LR4 Mono Sub Anchor, protect drum attacks with pure-wet Transient Shield, and trigger Send Throw, Freeze, Choke, Brake, Spring Kick or Reverse from MIDI clips.",
      ],
    ],
    credits:
      "Includes 48 factory presets with eight macros each, a 32-slot via-scaled modulation matrix, Undo/Redo and A/B compare.",
  },
  crestline: {
    kind: "Dispersive OTT, Bark clipper & safety limiter",
    hue: 54,
    bpm: 172,
    form: "horizon",
    tagline:
      "Dispersive chirp, phase-coherent OTT, 24-band Bark clipping and 4× safety limiting.",
    alt: "Crestline Waveform Horizon, 24-band Bark masking headroom meter, Dispersive Chirp group-delay canvas and four-stage dynamics workstation interface",
    body: "A four-stage loudness and crest-control workstation built for masters, drum buses, basses and vocals. Condition transient crest factor with flat-magnitude allpass dispersion while Sub Anchor protects low-end phase, compress cleanly through 257-tap FIR phase-coherent OTT, allocate clipping residual beneath a real-time 24-band Zwicker Bark masking floor, and hold output strictly beneath a 4× inter-sample peak safety ceiling.",
    features: [
      [
        "Flat-magnitude Dispersive Chirp & Sub Anchor",
        "4-, 8-, 12- and 16-order unity-magnitude biquad allpass cascades keep frequency response flat to ±0.001 dB while lowering peak-to-RMS crest factor ahead of nonlinear stages, with Sub Anchor protecting kick and sub-bass phase integrity.",
      ],
      [
        "Phase-coherent 3-band OTT & 24-band Bark clipper",
        "Upward-downward RMS multiband compression through 257-tap Blackman–Harris FIR crossovers (nulling below −110 dB at 0% Depth) feeds a 24-band Zwicker Bark perceptual masking clipper with 8× HIIR ADAA2 shaping that slashes audible intermodulation distortion.",
      ],
      [
        "4× safety limiting, Precision/Direct & BS.1770-4",
        "Hold inter-sample peaks strictly below ceiling with dual-stage Auto Release and continuous stereo Link in Precision mode (256 samples), or switch to Direct mode (0 samples) for live monitoring — complete with live LUFS, PLR, Auto-Gain, Delta and Peer Bus.",
      ],
    ],
    credits:
      "Includes 34 factory presets with eight loudness-compensated macros each, a 32-slot via-scaled modulation matrix, Undo/Redo and A/B compare.",
  },
  recoil: {
    kind: "Ballistic rhythm-to-pitch continuum",
    hue: 3,
    bpm: 174,
    form: "pendulum",
    tagline:
      "Boundary-locked ballistic fills that accelerate live drums across 30 Hz into pitched bass.",
    alt: "Recoil playable ballistic stage showing the 30 Hz temporal-fusion horizon, compressing hit pillars, live captured transient waveform, 2D Cutoff × Fusion sculpt pad and five deck stations",
    body: "A closed-loop ballistic rhythm-to-pitch continuum instrument and live break-to-tone audio effect built for Neuro, Jungle, IDM, Tech House, Hip-Hop, Phonk, Synthwave and Dreamwave. Accelerate live captured drum transients, dropped audio samples or six built-in studio hits across the ~30 Hz temporal-fusion threshold until rhythmic ratchets melt into phase-locked bass, leads and stereo chords — landing sample-exact on Beat 1 with 0-sample latency.",
    features: [
      [
        "Closed-Loop BallisticSolver, Dynamics & Beat-1 Release",
        "Piecewise 8-point Gauss–Legendre boundary-value integration guarantees an exact integer cycle count across Accel, Rebound, Arc, Gravity and Stutter shapes — with live Dynamics contours (gravity decay to crescendo), Cut/Snap/Ring Beat-1 release, Touch Play and instant WAV/MIDI drag-out.",
      ],
      [
        "Sample Drop, 4-Slot Hit History & Spectral-Matched Fusion",
        "Drop WAV/AIFF/FLAC/OGG one-shots (embedded in your DAW session), lock or Pin any of the last four band-filtered live hits, and fuse PSOLA grains into a single-clock harmonic carrier (Pure, Growl, Saw, Metal or live spectral Matched) with quadrature stereo Chords over an LR4 Mono Sub Anchor.",
      ],
      [
        "23-Model Studio Filter, ADAA2 Drive & Hadamard Space",
        "Shape upper-band ballistic energy with bidirectional Fusion Sweep across 23 filter topologies, analytic RMS-compensated ADAA2 saturation, flat-magnitude allpass dispersion, unitary 4×4 Hadamard stereo diffusion and automatic dry groove ducking.",
      ],
    ],
    credits:
      "Includes 36 factory presets with eight bespoke macros each, a live Fusion modulation source, a 32-slot via-scaled modulation matrix, Undo/Redo and A/B compare.",
  },
  tessera: {
    kind: "2D Voronoi timbre-terrain granular synthesizer",
    hue: 180,
    bpm: 120,
    form: "voronoi",
    tagline:
      "Play any sound as a 2D Voronoi mosaic with Silk WSOLA, 23 filters and Kronecker Halo.",
    alt: "Tessera 2D Voronoi timbre-terrain granular synthesizer showing 96 Lloyd-relaxed glacial facets, orbiting cursor, zoomed grain window prism, 2D filter sculpt pad and deck controls",
    body: "Drop any audio file or play six built-in soundscapes tessellated into 96 Lloyd-relaxed Voronoi cells across Timbre, Pitch and Time projections. Twelve polyphonic and MPE voices run Silk, Cloud and Prism extrema-locked grain engines with YIN pitch-locking and rate-aware mid-overlap WSOLA, feeding 23 studio filters, ADAA2 warmth, lowest-note mono sub lock and an 8×8 Kronecker Halo.",
    features: [
      [
        "2D Voronoi timbre terrain & live Touch play",
        "Deterministic offline acoustic analysis extracts YIN pitch, 16-band spectral centroid, flatness, flux and extrema density to relax 96 convex facets. Play polyphonic clouds directly with your mouse, right-click any cell to Freeze, orbit along parametric paths, or drag WAV ↗ straight onto your DAW timeline.",
      ],
      [
        "Silk, Cloud & Prism extrema-locked grains",
        "Rate-aware mid-overlap WSOLA phase continuation, C² Tukey-to-Hann² adaptive grain windows, measured stereo coherence loudness compensation, and per-grain upward-pitch anti-aliasing keep pads silky smooth and attacks crisp across four octaves.",
      ],
      [
        "23 studio filters, Mono Sub Lock & Kronecker Halo",
        "Per-voice 1×/2×/4× oversampled studio filters with exact response plots over a 32-band spectrum, ADAA2 warmth, lowest-note 24 dB/oct Linkwitz–Riley mono sub lock, and passive 8×8 Kronecker unitary diffusion with octave shimmer.",
      ],
    ],
    credits:
      "Includes 36 factory presets with eight macros each, a 32-slot via-scaled modulation matrix, MPE, Mutate, Undo/Redo and A/B compare.",
  },
  halide: {
    kind: "Wavetable, thru-zero FM & dual nonlinear-filter synthesizer",
    hue: 278,
    bpm: 120,
    form: "octahedron",
    tagline:
      "Crystalline wavetables, thru-zero linear FM, ten nonlinear filters and Hadamard space.",
    alt: "Halide wavetable and thru-zero linear FM polyphonic synthesizer showing its 3D wavetable crystal ribbon, dual nonlinear filter refraction spectrum, ADAA1 shaper curve, stereo bloom vectorscope and deck controls",
    body: "Twelve polyphonic and MPE voices pair 16 band-limited mip-mapped wavetables and five phase or amplitude modifiers with pitch-stable thru-zero linear FM, balanced ring modulation and six Strike transient exciters. Sculpt through ten nonlinear filter topologies in Series, Parallel, Split or Cross-FB routing around an antiderivative-antialiased inter-stage shaper, clean pitch-locked sub anchor and three-stage Stereo Space.",
    features: [
      [
        "16 mip-mapped wavetables, modifiers & thru-zero linear FM",
        "Scan 16-frame mip-mapped wavetables with PhaseBend, HardSync, WaveWrap, EdgeXOR and Tilt modifiers, equal-power stereo unison, pitch-stable thru-zero linear FM from Oscillator B, ring modulation and six velocity-shaped Strike transient exciters.",
      ],
      [
        "Ten nonlinear filters & inter-stage ADAA1 shaper",
        "Route Sine LP 24, Comp LP 24, Edge LP 24, Morph 12, Diode 18, Phase Warp, Comb+, Comb−, BP 24 and HP 24 in Series, Parallel, Split or Cross-FB around a five-mode ADAA1 shaper and audio-rate Filter 1 FM under 1×/2×/4× HIIR oversampling.",
      ],
      [
        "Playable prism stage & three-stage Stereo Space",
        "Drag directly across the 3D Wavetable Crystal Ribbon, audition chords live with Play M7 and Hold, drag dual filter pole orbs over a live 48-band spectrum, drag WAV stems into your DAW, and polish with Symphonic Ensemble, 6-stage Stereo Phaser and 8-tap Hadamard Crystal Echo.",
      ],
    ],
    credits:
      "Includes 57 factory presets with eight level-compensated macros each, a 32-slot via-scaled modulation matrix, MPE, Mutate, Undo/Redo and A/B compare.",
  },
  coriolis: {
    kind: "Cross-feedback modulation & morphing space FX",
    hue: 278,
    bpm: 135,
    form: "vortex",
    tagline:
      "Four cross-coupled modulation nodes, nonlinear resonance and a live spring-morph arena.",
    alt: "Coriolis Orbital Morph Arena, cross-feedback routing filaments, Van der Pol phase portrait and four-node modulation workstation interface",
    body: "A four-node cross-feedback modulation, nonlinear resonance and live audio-morphing effect built for Neuro, Jungle, IDM, Tech House, Hip-Hop, Phonk, Synthwave and Dreamwave. Load any of eight engines — Phaser-DDL, 3D binaural Doppler, Van der Pol relaxation entrainment, 3-band Tunable Cavity, 8-voice Octa-Chorus, 6-tap Kronecker Vortex, Micro-Pitch and Non-Lin Halo — into nodes A, B, C and D, wire them through Serial, Dual, Quad or Cross topologies stabilized by a passive energy tank, and perform live with Latch or Spring return, Freeze and an LR4 Mono Sub Shield.",
    features: [
      [
        "Eight hardware-derived engines across four nodes",
        "Combine 4–12 stage asymmetric Phaser-DDL, physical 3D binaural Doppler orbit, bounded Van der Pol nonlinear snarl, 264/736/6332 Hz Tunable Cavity, 8-voice Octa-Chorus, 6-tap Kronecker Vortex, dual-window Micro-Pitch and Non-Lin Halo in any slot.",
      ],
      [
        "Live Orbital Morph Arena, Spring return & Freeze",
        "Drag the central orb across Morph and Swirl in Latch mode or arm critically damped Spring return for expressive mouse throws, lock delay and halo loops indefinitely with Freeze, and let Env to Morph or Duck follow input or sidechain dynamics.",
      ],
      [
        "Cross-feedback energy tank, Sub Shield & 23-model Post Filter",
        "Bipolar B to A, D to C and Spiral loops pass through asymmetric ESP bus saturation and a passive energy tank that stays bounded at extreme regeneration, while an LR4 Mono Sub Shield protects sub-bass beneath the 23-model Post Filter and 1 kHz Tilt.",
      ],
    ],
    credits:
      "Includes 36 factory presets with eight loudness-compensated macros each, a 32-slot via-scaled modulation matrix, Undo/Redo and A/B compare.",
  },
  vernier: {
    kind: "Sampler with converter grit & morphing z-plane filter",
    hue: 250,
    bpm: 172,
    form: "caliper",
    tagline:
      "Loop any sample through a 4–48 kHz converter and a sixteen-model z-plane filter.",
    alt: "Vernier sampler synthesizer showing the caliper over its source waveform with the loop window's jaws and voice playheads, the z-plane pole map and filter response, the converter's staircase, the voices and stereo field card and deck controls",
    body: "A twelve-voice polyphonic and MPE sampler built for Jungle, Drum & Bass, UK Garage, Footwork, Techno, House, Halftime and experimental music. Play 12 built-in scan tables, 12 built-in samples or your own dropped WAV, AIFF or FLAC in Chromatic, Wavescan, Slice or Loop Synth mode through a loop window you set with the caliper's jaws, then resample every voice through a vintage converter clocked from 4 kHz to 48 kHz and a sixteen-model morphing z-plane filter before bus drive, ensemble, dub delay and a shimmer room.",
    features: [
      [
        "24 built-in sources, your own sample, four play modes & three ways to play time",
        "Scan 64-frame tables smooth or stepped, map up to 16 transient slices from C4 up, or drop your own sample of up to 30 s with its pitch detected and kept inside your session, then play the loop window forward, reversed, ping-pong, stepped or once, as tape, stretched at the key's pitch or hit by hit in Beats, from standstill to four times as fast or fitted to bars of your tempo.",
      ],
      [
        "Sample-and-hold converter & 6- or 12-pole z-plane filter",
        "Hold each voice at a 4–48 kHz clock with 6- to 24-bit quantisation, optional µ-law, Hold, Linear, Cubic or Sinc reading, a Butterworth, Warm 12 dB or Raw output filter and a soft preamp, then morph between two pole-zero shapes in sixteen z-plane models with Transform, Drive, key tracking and a filter envelope.",
      ],
      [
        "Playable caliper stage, dub delay & shimmer room",
        "Drag the caliper's jaws over the whole waveform to set the loop window, drag up and down to sweep the converter clock, watch per-voice playheads cross the crossfaded seam, drag a rendered WAV into your DAW, and finish with bus drive, ensemble, a tempo-synced ping-pong dub delay and an octave-up shimmer room.",
      ],
    ],
    credits:
      "Includes 60 factory presets with eight level-compensated macros each, six drawable modulators, a 32-slot via-scaled modulation matrix, MPE, Mutate, Undo/Redo and A/B compare.",
  },
  catenary: {
    kind: "Physical-modeling, VPM & formant-exciter synthesizer",
    hue: 334,
    bpm: 128,
    form: "chladni",
    tagline:
      "Dispersive waveguides, 16-mode Chladni bodies, VPM carriers and 3-band formant cavities.",
    alt: "Catenary physical-modeling, VPM and formant-exciter synthesizer showing its 3D catenary waveguide over a Chladni nodal plate, 3-band formant and filter spectrum, 16-mode modal body bars, Chamber Bloom vectorscope and deck controls",
    body: "Twelve polyphonic and MPE voices pair six physical exciters and four pitch-stable VPM carriers with six phase-delay-compensated dispersive waveguides and eight 16-mode 2D modal bodies in Series, Parallel, Coupled or Split routing. Shape through an exact-response 3-band formant skirt cavity, eight nonlinear sculpt filters with ADAA2 stage warmth, a clean pitch-locked sub anchor, a 4-lane tempo-synced Free EG Gesture Looper and a 4-line Hadamard Glide Diffusion Chamber.",
    features: [
      [
        "Six dispersive waveguides & eight 16-mode modal bodies",
        "Play Pluck String, Bowed String, Open Bore, Brass Lip, Single Reed and Metal Tube waveguides tracking within 1 cent across C1–C6, coupled to Glass Plate, Steel Sheet, Hollow Wood, Marimba Bar, Stretched Latex, Quartz Rod, Bowed Bell and Chladni Plate 2D eigenmodes.",
      ],
      [
        "Hybrid physical exciter, VPM carrier & 3-band formant skirt",
        "Combine Mallet, Pick, Bow, Breath, Scrape and Click exciters with keytracked formant noise, four pitch-stable VPM modes with equal-power unison, a 3-band parallel formant skirt cavity, eight exact-response post-filters with ADAA2 saturation and a clean sub anchor.",
      ],
      [
        "Playable Chladni stage, 4-lane Free EG & Glide Chamber",
        "Drag directly across the 3D Catenary Waveguide and Chladni Plate as an XY modulation pad (with optional TOUCH audition, HOLD chord latch and WAV stem drag-out), record and loop four Free EG gesture lanes alongside 1-gesture MORPH, and bloom through a 6-tap Early Room and ±12 st Hadamard Glide Tank.",
      ],
    ],
    credits:
      "Includes 74 factory presets with eight level-compensated macros each, a 32-slot via-scaled modulation matrix, MPE, Mutate, Undo/Redo and A/B compare.",
  },
};

export const isProductSlug = (value: string): value is ProductSlug =>
  Object.hasOwn(studio.products, value);

export const PRODUCT_SLUGS: ProductSlug[] = Object.keys(studio.products).filter(
  isProductSlug
);

// What a host loads each plug-in as: an instrument, an audio effect (Audio Unit Music Effect on
// macOS) or a MIDI effect (Audio Unit MIDI FX). The catalogue filters by it; the install notes
// name the Audio Unit type from it.
const FAMILY: Partial<Record<ProductSlug, ProductFamily>> = {
  "livecut-redux": "effect",
  "pole-field": "effect",
  "prism-vein": "effect",
  continuum: "effect",
  bench: "effect",
  conduit: "effect",
  diptych: "effect",
  aperture: "effect",
  remanence: "effect",
  crestline: "effect",
  recoil: "effect",
  coriolis: "effect",
  cutline: "midi",
  ligature: "midi",
};

export const FAMILIES: readonly { id: ProductFamily; label: string }[] = [
  { id: "instrument", label: "Instruments" },
  { id: "effect", label: "Effects" },
  { id: "midi", label: "MIDI" },
];

const buildProduct = (slug: ProductSlug): Product => {
  const meta: StudioProductMeta = studio.products[slug];
  const detail = PRODUCT_DETAILS[slug];
  const base: ProductBase = {
    slug,
    family: FAMILY[slug] ?? "instrument",
    name: meta.name,
    artifacts: meta.artifacts,
    bundle: meta.bundle,
    manufacturerCode: meta.manufacturerCode,
    pluginCode: meta.pluginCode,
    license: meta.license,
    ...detail,
  };
  if (meta.tier === "paid") {
    return {
      ...base,
      tier: "paid",
      price: meta.price ?? 0,
      firstEdition: meta.firstEdition ?? studio.store.bundle.edition,
    };
  }
  return { ...base, tier: "free" };
};

export const PRODUCTS_BY_SLUG: Record<ProductSlug, Product> = {
  aperture: buildProduct("aperture"),
  bench: buildProduct("bench"),
  catenary: buildProduct("catenary"),
  conduit: buildProduct("conduit"),
  continuum: buildProduct("continuum"),
  coriolis: buildProduct("coriolis"),
  crestline: buildProduct("crestline"),
  cutline: buildProduct("cutline"),
  datum: buildProduct("datum"),
  diptych: buildProduct("diptych"),
  halide: buildProduct("halide"),
  ligature: buildProduct("ligature"),
  lineage: buildProduct("lineage"),
  "livecut-redux": buildProduct("livecut-redux"),
  "pole-field": buildProduct("pole-field"),
  "prism-vein": buildProduct("prism-vein"),
  recoil: buildProduct("recoil"),
  remanence: buildProduct("remanence"),
  "strike-body": buildProduct("strike-body"),
  tessera: buildProduct("tessera"),
  "torus-glide": buildProduct("torus-glide"),
  "tract-form": buildProduct("tract-form"),
  valence: buildProduct("valence"),
  vernier: buildProduct("vernier"),
};

export const PRODUCTS: Product[] = PRODUCT_SLUGS.map(
  (slug) => PRODUCTS_BY_SLUG[slug]
);

// One sculpture per plug-in, named for what it draws. The hero's picker and the product pages
// show each plug-in's own form; app/sculpture/forms/<id>.ts builds it.
const FORM_LABELS: Record<SculptureFormId, string> = {
  monoliths: "Monoliths",
  prisms: "Prisms",
  rings: "Rings",
  tube: "Tube",
  helix: "Helix",
  membrane: "Membrane",
  strata: "Strata",
  piston: "Piston",
  lattice: "Lattice",
  knot: "Knot",
  wavetable: "Wavetable",
  geodesic: "Geodesics",
  triad: "Triad",
  dipole: "Dipole",
  panels: "Panels",
  iris: "Iris",
  spools: "Spools",
  horizon: "Horizon",
  pendulum: "Pendulum",
  voronoi: "Voronoi",
  octahedron: "Octahedron",
  vortex: "Vortex",
  caliper: "Caliper",
  chladni: "Chladni",
};

export const SCULPTURE_FORMS: SculptureForm[] = PRODUCTS.map(
  ({ form, slug }) => ({
    id: form,
    label: FORM_LABELS[form],
    product: slug,
  })
);

export const FIELD_GUIDE_CHAPTERS: FieldGuideChapter[] = [
  {
    num: "Chapter 01",
    slug: "pole-field",
    href: "/learn/pole-field",
    status: "Live Interactive Guide",
    live: true,
    hue: PRODUCTS_BY_SLUG["pole-field"].hue,
    title:
      "Painting With Poles: 14-Pole Z-Plane Morphing & Burg LPC Imprinting",
    summary:
      "Drag poles and zeros on a live unit circle, hear why naive biquad morphing explodes while log-polar interpolation stays silky, A/B inter-stage ADAA2 saturation, and imprint resonances from any sound using 14th-order Burg LPC.",
    topics: [
      "Unit Circle & Bilinear Z-Plane",
      "Cytomic TPT SVF + OTA Damping",
      "Log-Polar vs Cartesian Stability",
      "ADAA2 Anti-Aliasing",
      "14th-Order Burg LPC",
    ],
  },
  {
    num: "Chapter 02",
    slug: "tract-form",
    href: null,
    status: "Coming Next",
    live: false,
    hue: PRODUCTS_BY_SLUG["tract-form"].hue,
    title:
      "Why Sub-Bass Falls Apart: Phase-Locked Subs, Reese Stacks & Wavefolding",
    summary:
      "Hear phase cancellation tear a detuned reese apart, lock a pure sine sub to the master phase beneath a note-tracking LR4 split whose lag is compensated and turned by Fit, keep clipper regrowth out of the sub band with a post-clip LR8 high-pass, and inspect 5-cell West Coast wavefolder ADAA2 antiderivatives.",
    topics: [
      "Phase-Compensated LR4 Sub Lock",
      "Post-Clip LR8 Growl High-Pass",
      "Reese Stacks & Note-Tracking Filters",
      "Pre/Post Formant Tracts",
      "HIIR Polyphase Oversampling",
    ],
  },
  {
    num: "Chapter 03",
    slug: "torus-glide",
    href: null,
    status: "In Production",
    live: false,
    hue: PRODUCTS_BY_SLUG["torus-glide"].hue,
    title:
      "Endless Pitch & Dark Harmony: Bar-Locked Shepard Spirals & Voice-Led Bends",
    summary:
      "Build phase-coherent 7-octave Shepard-Risset bass risers locked to host PPQ, normalize loudness with constant-RMS Hann² bells, and solve Tymoczko minimal-distance voice leading across Scale Gravity Wells.",
    topics: [
      "Unwrapped PPQ Phase Torus",
      "Constant-RMS Hann² Bells",
      "Tymoczko Voice Leading",
      "Scale & JI Gravity Wells",
    ],
  },
  {
    num: "Chapter 04",
    slug: "cutline",
    href: null,
    status: "Planned",
    live: false,
    hue: PRODUCTS_BY_SLUG.cutline.hue,
    title: "Drum grids, performance fills and MIDI slicing",
    summary:
      "Follow a beat from its three density layers to MIDI output, then hold a PLAY gesture and hear how the sequencer returns to the groove in phase.",
    topics: [
      "Layered patterns",
      "Four scenes",
      "Quantized PLAY gestures",
      "Macros and Motion",
      "MIDI Slicer",
    ],
  },
  {
    num: "Chapter 05",
    slug: "livecut-redux",
    href: null,
    status: "Planned",
    live: false,
    hue: PRODUCTS_BY_SLUG["livecut-redux"].hue,
    title: "Causal Cubic Resampling & Zero-Click Breakbeat Slicing",
    summary:
      "Deconstruct how Livecut Redux (GPL-3.0 free forever) captures rolling audio rings, performs causal cubic tape braking and pitch-climbing ratchets, and guards output peaks with a memoryless C² limiter.",
    topics: [
      "Causal Cubic Resampling",
      "Memoryless C² Limiter",
      "Ring Buffer Capture",
      "GPL-3.0 Heritage",
    ],
  },
  {
    num: "Chapter 06",
    slug: "strike-body",
    href: null,
    status: "Planned",
    live: false,
    hue: PRODUCTS_BY_SLUG["strike-body"].hue,
    title:
      "Phase-Locked Drums: 24-Mode Nonlinear Shells & Series Allpass Dispersion",
    summary:
      "See why layered drum samples lose punch to sub-millisecond phase cancellation, excite 24 Bessel & Kirchhoff modal oscillators with six physical mallets, and build a 16-stage flat-magnitude allpass Disperser.",
    topics: [
      "40 ms Transient Phase Alignment",
      "24-Mode Nonlinear Tensioned Shells",
      "16-Stage Series Allpass Disperser",
      "Sympathetic Wire Buzz & Hadamard Room",
    ],
  },
  {
    num: "Chapter 07",
    slug: "lineage",
    href: null,
    status: "Planned",
    live: false,
    hue: PRODUCTS_BY_SLUG.lineage.hue,
    title:
      "Non-Destructive Resampling: Lock-Free Strata Printing & Lowest-Note Sub Lock",
    summary:
      "Replace manual DAW bounce-and-reimport loops with lock-free triple-buffered generation stacking, equal-power wrap crossfading, LR4 band-split Strata crossovers, and polyphonic Reese voicings anchored to the lowest active chord note.",
    topics: [
      "Lock-Free Triple-Buffered Print Ring",
      "Equal-Power Loop Crossfade & Scrub",
      "LR4 Strata Band-Split Crossover",
      "Poly 4 Lowest-Note Mono Sub Lock",
    ],
  },
  {
    num: "Chapter 08",
    slug: "datum",
    href: null,
    status: "Planned",
    live: false,
    hue: PRODUCTS_BY_SLUG.datum.hue,
    title:
      "Phase-Locked Kick Synthesis: Analytical Splines, Schroeder Crest & Sub-Link",
    summary:
      "Integrate kick pitch splines analytically with Gauss-Legendre quadrature, lower harmonic crest factor with Schroeder & Peak-Min phase solvers, eliminate DC offset in asymmetric shapers, and phase-lock kicks against a live sidechain sub-bass.",
    topics: [
      "Gauss-Legendre Analytical Pitch Phase",
      "Schroeder & Peak-Min Crest Solver",
      "Analytic DC-Cancelled ADAA2 Shaping",
      "Sub-Link Live Sidechain Phase Alignment",
    ],
  },
  {
    num: "Chapter 09",
    slug: "prism-vein",
    href: null,
    status: "Planned",
    live: false,
    hue: PRODUCTS_BY_SLUG["prism-vein"].hue,
    title:
      "Spectral Color Bass: 4× COLA Prism Vocoding, Bark Auto-Tame & Sub Shielding",
    summary:
      "Build a zero-allocation 2-for-1 stereo STFT prism engine with exact Hann² COLA overlap-add, protect drum transients via unity-sum dual-RMS separation, lock mono sub-bass with an LR4 Sub Shield, and tame resonance spikes across 24 Bark bands.",
    topics: [
      "2-for-1 Stereo STFT (4× Hann² COLA)",
      "24-Band Bark Auto-Tame",
      "Unity-Sum Transient Shield",
      "Just-Intonation Harmonic Lattice",
    ],
  },
  {
    num: "Chapter 10",
    slug: "ligature",
    href: null,
    status: "Planned",
    live: false,
    hue: PRODUCTS_BY_SLUG.ligature.hue,
    title:
      "Voice-Led Modulation: Eight Bridge Routes & Backtimed Launch Scheduling",
    summary:
      "Voice each chord nearest to the one before so the voices barely move across a key change, compare eight modulation routes from common-tone pedals and pivot chords to Neapolitan, diminished and hexatonic-pole bridges, and schedule every bridge backwards from its landing so a late launch still lands on the phrase.",
    topics: [
      "Minimal-Motion Voice-Leading",
      "Eight Modulation Route Families",
      "Pivot Chords & Hexatonic Poles",
      "Backtimed, Squeezable Bridge Scheduling",
    ],
  },
  {
    num: "Chapter 11",
    slug: "valence",
    href: null,
    status: "Planned",
    live: false,
    hue: PRODUCTS_BY_SLUG.valence.hue,
    title:
      "Virtual-Analog & Spectral Bass: Saw Stack Density, Post-Pole-1 Ladders & Hilbert Shift",
    summary:
      "Derive constant-RMS 9-saw Saw Stack phase spread, post-pole-1 asymmetric ladder feedback, elliptic two-path allpass Hilbert Bode frequency shifting, and closed-form ADAA2 waveshapers from first principles.",
    topics: [
      "1/sqrt(N) Saw Stack & Quadrature Unison",
      "Post-Pole-1 Ladder & Continuous VariSlope",
      "Elliptic Allpass Hilbert FreqShift",
      "Closed-Form ADAA2 Shapers & Pedal Drives",
    ],
  },
  {
    num: "Chapter 12",
    slug: "continuum",
    href: null,
    status: "Planned",
    live: false,
    hue: PRODUCTS_BY_SLUG.continuum.hue,
    title:
      "Moving Partials, Not Waveforms: Peak Picking, 1-D Optimal Transport & Phase-Locked Lobe Shifting",
    summary:
      "Pick a frame's partials against the local spectral floor, pair them with a target's tones by the monotone 1-D optimal-transport coupling, move each main lobe whole with Laroche–Dolson phase rotation, and send an echo back round the same mover so each repeat resolves further.",
    topics: [
      "Peak Picking Against the Local Floor",
      "Monotone 1-D Optimal Transport",
      "Laroche–Dolson Lobe Shifting",
      "Energy-Preserving Share-Out",
      "A Resolving Echo Inside the STFT",
    ],
  },
  {
    num: "Chapter 13",
    slug: "bench",
    href: null,
    status: "Planned",
    live: false,
    hue: PRODUCTS_BY_SLUG.bench.hue,
    title:
      "Structural Modularity & Drawable Poly-ADAA2: Fuzzy STN, Exact Bilinear LR4 & SAV Modal Rattle",
    summary:
      "Build a unity-reconstructing 3-way Fuzzy STN STFT splitter alongside phase-matched 3-Band LR4 and HIIR oversampled lanes, compile arbitrary user-drawn waveshaper curves into exact closed-form piecewise-linear ADAA2 antiderivatives, and stabilize nonlinear modal collision rattles with Scalar Auxiliary Variables.",
    topics: [
      "3-Way Fuzzy STN Raised-Cosine Masks",
      "Drawable Piecewise-Linear Poly-ADAA2",
      "HIIR-Matched Phase-Coherent Dry/Wet",
      "SAV Energy-Stable Modal Collision",
      "Audio-Rate Loopback Self-PM & Schumann PLL",
    ],
  },
  {
    num: "Chapter 14",
    slug: "conduit",
    href: null,
    status: "Planned",
    live: false,
    hue: PRODUCTS_BY_SLUG.conduit.hue,
    title:
      "Cross-Track Acoustic Force-Fields: Quadrature Spectral Parting & Zero-Ripple 0° Sub Phase Servos",
    summary:
      "Replace sidechain pumping with energy-conserving Hilbert quadrature Mid-to-Side spectral parting across 24 Parseval-calibrated Bark bands, derive a zero-ripple 4+4 elliptic Hilbert self-phase reference for click-free 0° kick-sub phase locking across 20–400 Hz, and stream cross-track fields over a lock-free atomic Peer Bus.",
    topics: [
      "Parseval-Calibrated 24-Band Bark STFT",
      "Energy-Conserving Quadrature Stereo Parting",
      "Zero-Ripple 4+4 Elliptic Hilbert Phase Servo",
      "Sympathetic Phase-Coherent Harmonic Magnet",
      "Lock-Free Atomic Cross-Track Peer Field Bus",
    ],
  },
  {
    num: "Chapter 15",
    slug: "diptych",
    href: null,
    status: "Planned",
    live: false,
    hue: PRODUCTS_BY_SLUG.diptych.hue,
    title:
      "One Filter, Every Product: Zero-Delay Feedback, Exact Responses & Scaled Modulation",
    summary:
      "Build a filter as a single primitive with coefficients computed apart from state, derive each model’s exact digital response so a picture can be tested against sines, and scale one modulation route by another without leaving the control-rate tick.",
    topics: [
      "TPT State-Variable & Ladder Topologies",
      "Exact Bilinear Responses to Nyquist",
      "Serial, Parallel & Mid/Side Sums",
      "Truth Tests With Sine Probes",
      "Via-Scaled Modulation Routes",
    ],
  },
  {
    num: "Chapter 16",
    slug: "aperture",
    href: null,
    status: "Planned",
    live: false,
    hue: PRODUCTS_BY_SLUG.aperture.hue,
    title:
      "Playable Non-Exponential Reverb: Dark Velvet Noise, 8×8 Kronecker FDNs & Passive-Tank Shimmer",
    summary:
      "Build a drift-free integer prefix-sum Dark Velvet Noise chamber that morphs from decay to reverse suction, couple four 8-line acoustic geometries through norm-preserving Givens butterflies and bilinear Jot absorption shelves, and keep in-loop stereo shimmer unconditionally bounded with a passive energy tank.",
    topics: [
      "Integer Prefix-Sum Dark Velvet Noise",
      "8×8 Kronecker Givens Scattering",
      "Bilinear Jot Multiband Decay Tilt",
      "Passive-Tank Decorrelated Shimmer",
      "Playable Raised-Cosine MIDI Choke Door",
    ],
  },
  {
    num: "Chapter 17",
    slug: "remanence",
    href: null,
    status: "Planned",
    live: false,
    hue: PRODUCTS_BY_SLUG.remanence.hue,
    title:
      "Physical Magnetic Tape: Jiles–Atherton WDF Hysteresis, 4-Head Hermite Transport & Kronecker Dub Loops",
    summary:
      "Couple a zero-allocation Wave Digital Filter head network directly to a Jiles–Atherton ferromagnetic hysteresis core, drive four fractional Catmull-Rom Hermite playback heads with capstan Doppler inertia, and stabilize supercritical 4×4 Kronecker dub feedback with a passive energy tank.",
    topics: [
      "Jiles–Atherton Ferromagnetic Hysteresis",
      "Wave Digital Filter Record/Play Head",
      "4-Head Fractional Hermite Capstan Transport",
      "Kronecker 4×4 Dub Feedback & Passive Energy Tank",
      "LR4 Mono Sub Anchor & Pure-Wet Transient Shield",
    ],
  },
  {
    num: "Chapter 18",
    slug: "crestline",
    href: null,
    status: "Planned",
    live: false,
    hue: PRODUCTS_BY_SLUG.crestline.hue,
    title:
      "Loudness Without Harshness: Dispersive Allpass Chirps, Phase-Coherent OTT & 24-Band Bark Masking Clipping",
    summary:
      "Derive unity-magnitude allpass dispersion that lowers crest factor without changing spectrum, build a 257-tap Blackman–Harris FIR OTT crossover that nulls below −110 dB at rest, allocate clipping error beneath a live 24-band Zwicker Bark masking floor with 8× HIIR ADAA2, and lock inter-sample peaks with a 4× lookahead safety limiter.",
    topics: [
      "Unity-Magnitude Dispersive Allpass Chirps",
      "257-Tap FIR Phase-Coherent 3-Band OTT",
      "24-Band Zwicker Bark Spreading & Terhardt ATH",
      "8× HIIR Oversampled ADAA2 Perceptual Clipping",
      "4× Inter-Sample Peak Lookahead Limiting & BS.1770-4",
    ],
  },
  {
    num: "Chapter 19",
    slug: "recoil",
    href: null,
    status: "Planned",
    live: false,
    hue: PRODUCTS_BY_SLUG.recoil.hue,
    title:
      "Across the 30 Hz Horizon: Closed-Loop Ballistic Integration, PSOLA Transient Fusion & Phase-Locked Sub Anchoring",
    summary:
      "Solve the boundary-value phase integral N = ∫f(t)dt with piecewise 8-point Gauss–Legendre quadrature so accelerating, rebounding and bouncing-ball percussion fills fuse seamlessly into MIDI pitch and land sample-exact on Beat 1, paired with sub-sample cubic-Hermite PSOLA grains and an LR4 mono sub crossover.",
    topics: [
      "30 Hz Psychoacoustic Temporal-Fusion Threshold",
      "Piecewise 8-Point Gauss–Legendre Boundary-Value Solver",
      "Sub-Sample Cubic-Hermite PSOLA Grain Pooling",
      "Single-Clock Phase-Locked Carrier & LR4 Mono Sub Anchor",
      "Unitary 4×4 Hadamard Upper-Band Diffusion & Dry Ducking",
    ],
  },
  {
    num: "Chapter 20",
    slug: "tessera",
    href: null,
    status: "Planned",
    live: false,
    hue: PRODUCTS_BY_SLUG.tessera.hue,
    title:
      "Voronoi Timbre Terrains: Rate-Aware Mid-Overlap WSOLA, Measured Stereo Coherence & 8×8 Kronecker Halo",
    summary:
      "Tessellate arbitrary audio into Lloyd-relaxed convex Voronoi cells via YIN and Goertzel descriptors, align overlapping grains right at their Hann overlap peak with measured stereo pairwise coherence, and keep polyphonic granular clouds grounded under a 24 dB/oct mono sub lock.",
    topics: [
      "Lloyd-Relaxed Sutherland–Hodgman Voronoi Maps",
      "Rate-Aware Mid-Overlap WSOLA & Extrema Anchors",
      "Measured Stereo Coherence Overlap Gain",
      "C² Adaptive Tukey-to-Hann² Windowing",
      "Lowest-Note LR4 Mono Sub Lock & 8×8 Kronecker Halo",
    ],
  },
  {
    num: "Chapter 21",
    slug: "halide",
    href: null,
    status: "Planned",
    live: false,
    hue: PRODUCTS_BY_SLUG.halide.hue,
    title:
      "Crystalline Hybrid Synthesis: Mip-Mapped Wavetables, Thru-Zero Linear FM & Nonlinear Dual Filters",
    summary:
      "Build band-limited 16-frame mip-mapped wavetables with phase and amplitude modifiers, pitch-stable thru-zero linear FM, exact small-signal-verified nonlinear ladders, diode, allpass and comb filters, closed-form ADAA1 inter-stage shaping and Hadamard stereo diffusion.",
    topics: [
      "Mip-Mapped Wavetables & Phase Modifiers",
      "Pitch-Stable Thru-Zero Linear FM",
      "Ten Exact Small-Signal Nonlinear Filter Topologies",
      "Closed-Form ADAA1 Inter-Stage Shapers",
      "3-Phase Symphonic Ensemble & 8-Tap Hadamard Echo",
    ],
  },
  {
    num: "Chapter 22",
    slug: "coriolis",
    href: null,
    status: "Planned",
    live: false,
    hue: PRODUCTS_BY_SLUG.coriolis.hue,
    title:
      "Cross-Feedback Modulation & Nonlinear Space: Asymmetric Phasers, Van der Pol Entrainment & 3D Doppler Orbits",
    summary:
      "Wire four interchangeable modulation nodes across Serial, Dual, Quad and Cross feedback graphs stabilized by a passive energy tank, derive exact analytical responses for 12-stage asymmetric phasers and 3-band resonant cavities, integrate bounded Van der Pol relaxation entrainment, and map physical binaural Doppler orbits.",
    topics: [
      "Asymmetric ZDF 12-Stage Phaser-DDL",
      "Bounded Van der Pol Entrainment",
      "Physical 3D Binaural Doppler Orbits",
      "Passive-Tank Cross-Feedback Routing",
      "Critically Damped Orbital Spring Morphing",
    ],
  },
  {
    num: "Chapter 23",
    slug: "vernier",
    href: null,
    status: "Planned",
    live: false,
    hue: PRODUCTS_BY_SLUG.vernier.hue,
    title:
      "Sampling Through a Vintage Converter: Loop Windows, Sample-and-Hold Clocks & Morphing Z-Plane Filters",
    summary:
      "Loop any source through a crossfaded, zero-locked window, read it at a 4–48 kHz sample-and-hold clock with bit-depth and µ-law quantisation, see where the reconstruction filter lets the images through, and morph a 6- or 12-pole z-plane filter between two pole-zero shapes.",
    topics: [
      "Crossfaded, Zero-Locked Loop Windows",
      "YIN Pitch Detection & Transient Slicing",
      "Sample-and-Hold Clocks, Bit Depth & µ-Law",
      "Reconstruction Filters & Their Image Bands",
      "Morphing 6- & 12-Pole Z-Plane Filters",
    ],
  },
  {
    num: "Chapter 24",
    slug: "catenary",
    href: null,
    status: "Planned",
    live: false,
    hue: PRODUCTS_BY_SLUG.catenary.hue,
    title:
      "Coupled Acoustic Physics: Phase-Compensated Dispersive Waveguides, 16-Mode Chladni Plates & Formant Skirts",
    summary:
      "Compensate Thiran fractional delay, cascaded dispersion allpasses, loop damping and DC blocking to hold waveguide tuning within 1 cent across five octaves, couple waveguides bidirectionally to 16-mode complex-phasor 2D plates, shape unvoiced and voiced formants with exact bilinear skirt cavities, and loop 4-lane Free EG gestures.",
    topics: [
      "Phase-Delay-Compensated Dispersive Waveguides",
      "Strictly Passive Loop Nonlinearity & Stick-Slip Valves",
      "16-Mode Complex-Phasor 2D Chladni Plates",
      "3-Band Bilinear Formant Skirt Cavities & ADAA2 Saturation",
      "4-Line Hadamard Glide Diffusion Chamber",
    ],
  },
  {
    num: "Track 0",
    slug: "foundations",
    href: null,
    status: "Planned",
    live: false,
    hue: 156,
    title: "Shipping Real-Time Safe, Signed 3-OS C++20 Audio Plugins",
    summary:
      "The production craft almost nobody writes down: enforcing [[clang::nonblocking]] & RealtimeSanitizer, lock-free StateMailbox<T>, Visage GPU SDF shaders, pluginval level 10, and notarized 3-OS GitHub CI.",
    topics: [
      "[[clang::nonblocking]] + RTSan",
      "Lock-Free StateMailbox",
      "Visage GPU SDF UI",
      "Signed 3-OS Release CI",
    ],
  },
];
