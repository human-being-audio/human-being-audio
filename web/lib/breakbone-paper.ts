export type StemKey =
  | "kick"
  | "main-snare"
  | "ghost-snare"
  | "hats"
  | "ride-crash"
  | "toms"
  | "clap-perc"
  | "room";

export interface StemMeta {
  readonly key: StemKey;
  readonly label: string;
  readonly short: string;
  readonly colorToken: string;
  readonly role: string;
}

export const STEMS: readonly StemMeta[] = [
  {
    colorToken: "var(--stem-kick)",
    key: "kick",
    label: "Kick",
    role: "Sub-bass fundamental and beater attack (40–180 Hz core + transient click)",
    short: "K",
  },
  {
    colorToken: "var(--stem-snare)",
    key: "main-snare",
    label: "Main Snare",
    role: "Primary accented backbeats and full shell/wire crack",
    short: "MS",
  },
  {
    colorToken: "var(--stem-ghost)",
    key: "ghost-snare",
    label: "Ghost Snare",
    role: "Quiet 16th-note shuffles, drags, and inner-groove wire taps",
    short: "GH",
  },
  {
    colorToken: "var(--stem-hats)",
    key: "hats",
    label: "Hats",
    role: "Closed and open hi-hat articulations, choke decays, and foot splashes",
    short: "H",
  },
  {
    colorToken: "var(--stem-ride)",
    key: "ride-crash",
    label: "Ride / Crash",
    role: "Long metallic ride pings, crashes, and cymbal wash above 2.5 kHz",
    short: "RC",
  },
  {
    colorToken: "var(--stem-toms)",
    key: "toms",
    label: "Toms",
    role: "Pitched rack and floor tom shells, resonant fills, and turnarounds",
    short: "TM",
  },
  {
    colorToken: "var(--stem-clap)",
    key: "clap-perc",
    label: "Clap / Perc",
    role: "Handclaps, rimshots, tambourines, shakers, and auxiliary percussion",
    short: "CP",
  },
  {
    colorToken: "var(--stem-room)",
    key: "room",
    label: "Room",
    role: "Causal diffuse stereo room reflections (>= 4 ms) and kit decay glue",
    short: "RM",
  },
] as const;

export interface TransformClip {
  readonly id: string;
  readonly label: string;
  readonly summary: string;
  readonly src: string;
}

export type StemMetric =
  | { readonly active: true; readonly sisdrDb: number }
  | { readonly active: false; readonly leakDb: number };

export interface StudioMixerDemo {
  readonly id: "unseen-174-break";
  readonly kind: "mixer";
  readonly title: string;
  readonly subtitle: string;
  readonly provenance: string;
  readonly durationSec: number;
  readonly unityNullDb: number;
  readonly detectedEvents: number;
  readonly mixSrc: string;
  readonly stems: Readonly<Record<StemKey, string>>;
  readonly transforms: readonly TransformClip[];
}

export interface EvalCompareDemo {
  readonly id: "r6-studio" | "r6-vintage" | "r5-longform";
  readonly kind: "compare";
  readonly title: string;
  readonly subtitle: string;
  readonly provenance: string;
  readonly benchmarkCode: string;
  readonly evalIndex: number;
  readonly durationSec: number;
  readonly avgSisdrDb: number;
  readonly unityNullDb: number;
  readonly detectedEvents: number;
  readonly mixSrc: string;
  readonly refStems: Readonly<Record<StemKey, string>>;
  readonly estStems: Readonly<Record<StemKey, string>>;
  readonly stemMetrics: Readonly<Record<StemKey, StemMetric>>;
}

export type AudioDemo = StudioMixerDemo | EvalCompareDemo;

const AUDIO_BASE = "/research/breakbone/audio";

const stemFiles = (
  dir: string,
  prefix = ""
): Readonly<Record<StemKey, string>> => ({
  "clap-perc": `${AUDIO_BASE}/${dir}/${prefix}clap-perc.flac`,
  "ghost-snare": `${AUDIO_BASE}/${dir}/${prefix}ghost-snare.flac`,
  hats: `${AUDIO_BASE}/${dir}/${prefix}hats.flac`,
  kick: `${AUDIO_BASE}/${dir}/${prefix}kick.flac`,
  "main-snare": `${AUDIO_BASE}/${dir}/${prefix}main-snare.flac`,
  "ride-crash": `${AUDIO_BASE}/${dir}/${prefix}ride-crash.flac`,
  room: `${AUDIO_BASE}/${dir}/${prefix}room.flac`,
  toms: `${AUDIO_BASE}/${dir}/${prefix}toms.flac`,
});

export const AUDIO_DEMOS: readonly AudioDemo[] = [
  {
    detectedEvents: 94,
    durationSec: 5.52,
    id: "unseen-174-break",
    kind: "mixer",
    mixSrc: `${AUDIO_BASE}/unseen-174-break/mix.flac`,
    provenance:
      "Held-out CC0 acoustic kit · Shipping C++20 breakbone-cli + Breakbone-v3.bbm · 48 kHz stereo",
    stems: stemFiles("unseen-174-break"),
    subtitle:
      "Solo, mute, or sum all 8 isolated stems live, then audition zero-bleed musical transformations built directly on the decompiled break.",
    title: "174 BPM Breakbeat — 8-Stem Mixer & Musical Edits",
    transforms: [
      {
        id: "snare-up",
        label: "Snare +4 st (Body)",
        summary:
          "Main snare shell shifted up 4 semitones while cymbals, kick, toms, ghost shuffle, and room remain pitch-locked.",
        src: `${AUDIO_BASE}/unseen-174-break/snare-up.flac`,
      },
      {
        id: "snare-down",
        label: "Snare −4 st (Body)",
        summary:
          "Main snare pitched down into deeper neuro weight with zero pitch artifacts on overlapping rides or hats.",
        src: `${AUDIO_BASE}/unseen-174-break/snare-down.flac`,
      },
      {
        id: "ghost-rescue",
        label: "Ghost Rescue (ADAA2)",
        summary:
          "Quiet ghost-snare taps boosted and soft-clipped forward without altering the main backbeat or cymbals.",
        src: `${AUDIO_BASE}/unseen-174-break/ghost-rescue.flac`,
      },
      {
        id: "kick-swap",
        label: "Sub-Kick Swap",
        summary:
          "Acoustic kick replaced by a phase-locked modern sub-kick while preserving the original kit room glue and beater click.",
        src: `${AUDIO_BASE}/unseen-174-break/kick-swap.flac`,
      },
    ],
    unityNullDb: -138.2,
  },
  {
    avgSisdrDb: 5.48,
    benchmarkCode: "8-Stem Studio",
    detectedEvents: 94,
    durationSec: 4,
    estStems: stemFiles("r6-studio", "bb-"),
    evalIndex: 2,
    id: "r6-studio",
    kind: "compare",
    mixSrc: `${AUDIO_BASE}/r6-studio/mix.flac`,
    provenance:
      "Held-out CC0 kit · 8-stem validation break (Clip #2) · Shipping C++20 breakbone-cli + Breakbone-v3.bbm",
    refStems: stemFiles("r6-studio", "ref-"),
    stemMetrics: {
      "clap-perc": { active: true, sisdrDb: 1.79 },
      "ghost-snare": { active: true, sisdrDb: 4.9 },
      hats: { active: true, sisdrDb: 5.05 },
      kick: { active: true, sisdrDb: 9.5 },
      "main-snare": { active: true, sisdrDb: 11.81 },
      "ride-crash": { active: false, leakDb: -60.8 },
      room: { active: true, sisdrDb: -0.59 },
      toms: { active: true, sisdrDb: 5.95 },
    },
    subtitle:
      "Playhead-locked A/B between held-out CC0 8-stem ground truth and unedited zero-oracle C++20 output — highlighting Toms (+5.95 dB), Main Snare (+11.81 dB), and −60.8 dB silent-stem rejection on unused Ride / Crash.",
    title: "Unseen CC0 Acoustic Kit (8-Stem Val, Clip #2)",
    unityNullDb: -138.7,
  },
  {
    avgSisdrDb: 5.39,
    benchmarkCode: "8-Stem Vintage",
    detectedEvents: 87,
    durationSec: 4,
    estStems: stemFiles("r6-vintage", "bb-"),
    evalIndex: 20,
    id: "r6-vintage",
    kind: "compare",
    mixSrc: `${AUDIO_BASE}/r6-vintage/mix.flac`,
    provenance:
      "Held-out CC0 kit · 60s/70s narrow-stereo tape chain · Shipping C++20 breakbone-cli",
    refStems: stemFiles("r6-vintage", "ref-"),
    stemMetrics: {
      "clap-perc": { active: true, sisdrDb: 5.03 },
      "ghost-snare": { active: true, sisdrDb: 5.7 },
      hats: { active: true, sisdrDb: 4.01 },
      kick: { active: true, sisdrDb: 9.49 },
      "main-snare": { active: true, sisdrDb: 10.17 },
      "ride-crash": { active: true, sisdrDb: 3.29 },
      room: { active: true, sisdrDb: 0.05 },
      toms: { active: false, leakDb: -27.6 },
    },
    subtitle:
      "Narrow-image tape-saturated vintage break separating overlapping Hats (+4.01 dB), Ride / Crash (+3.29 dB), Clap / Perc (+5.03 dB), and Ghost Snare (+5.70 dB) simultaneously.",
    title: "60s/70s Vintage Tape Break (Bench R6, Clip #20)",
    unityNullDb: -138.7,
  },
  {
    avgSisdrDb: 4.87,
    benchmarkCode: "8 s Long-Form",
    detectedEvents: 211,
    durationSec: 8,
    estStems: stemFiles("r5-longform", "bb-"),
    evalIndex: 9,
    id: "r5-longform",
    kind: "compare",
    mixSrc: `${AUDIO_BASE}/r5-longform/mix.flac`,
    provenance:
      "Held-out CC0 kit · 8 s multi-section OLA + Pass-1 Global Kit Fingerprint · C++20 breakbone-cli v0.2.2",
    refStems: stemFiles("r5-longform", "ref-"),
    stemMetrics: {
      "clap-perc": { active: true, sisdrDb: 3.82 },
      "ghost-snare": { active: true, sisdrDb: 3 },
      hats: { active: true, sisdrDb: 4.46 },
      kick: { active: true, sisdrDb: 11.63 },
      "main-snare": { active: true, sisdrDb: 8.79 },
      "ride-crash": { active: true, sisdrDb: 6.95 },
      room: { active: true, sisdrDb: -4.53 },
      toms: { active: false, leakDb: -27.8 },
    },
    subtitle:
      "Multi-window overlap-add with Pass-1 Global Kit Fingerprint across a 158.5 BPM groove-to-breakdown transition (strictly held-out CC0 kit) — hitting +11.63 dB Kick, +8.79 dB Main Snare, +6.95 dB Ride / Crash, +4.46 dB Hats, and −27.8 dB silent-stem rejection on inactive Toms.",
    title: "Multi-Section Track Excerpt (Bench R5, Clip #9 · 14–22 s)",
    unityNullDb: -138.5,
  },
] as const;

export interface ChronicleStage {
  readonly folio: string;
  readonly title: string;
  readonly catalyst: string;
  readonly experiment: string;
  readonly finding: string;
  readonly metricBadge: string;
}

export const CHRONICLE_STAGES: readonly ChronicleStage[] = [
  {
    catalyst:
      "Audit of Human Being Audio's 30-plugin suite for genuinely unsolved problems in drum & bass, neurofunk, and jungle production.",
    experiment:
      "Proposed Breakbone: decompiling a single fused stereo drum break back into editable stems (including main vs. ghost snare separation) and sub-millisecond MIDI with exact phase-coherent unity sum.",
    finding:
      "Founder zeroed in exclusively on Breakbone, insisting on zero compromises in separation quality, strict commercial data provenance, and disciplined compute before writing a single plugin line.",
    folio: "I",
    metricBadge: "Origin · Dec 18, 01:38 UTC",
    title: "Inception & Rule Zero Selection",
  },
  {
    catalyst:
      "Can pure unsupervised DSP prove the musical workflow before spending GPU time?",
    experiment:
      "Built three zero-ML stereo Itakura–Saito NMFD solvers on Apple Silicon MPS and auditioned snare retuning, ghost rescue, and kick swapping on both CC0 multi-mic truth and 174 BPM breaks.",
    finding:
      "Proved the producer workflow works audibly with −170 dB unity null — and exposed the hard ceiling of unsupervised math: 8.9 s runtime, untyped layers, metallic phase swirl, and transient bleed on overlapping hits.",
    folio: "II",
    metricBadge: "Proof 1 · 0 ML weights · 8.9 s",
    title: "Proof 1 — Unsupervised Stereo IS-NMFD",
  },
  {
    catalyst:
      "Replace anonymous NMFD atoms with sub-millisecond neural drum event localization that explicitly separates main backbeats from quiet ghost shuffles.",
    experiment:
      "Curated a 100% commercially clean corpus of CC0, CC BY 4.0 and studio-owned drums and trained a zero-downsampling Macaron Conformer at 375 fps (2.67 ms hop), scaling it to 6 layers and 9 primary drum classes (+ any_snare) across 313 strictly kit-disjoint training kits.",
    finding:
      "Achieved 0.9418 global F1 @ 20 ms on strictly drummer-disjoint real human GMD audio (Main Snare 0.996, Tom 0.954, 0.46 ms median error on R3 studio) in 16.9 ms on M4 MPS / 147.3 ms on PyTorch CPU.",
    folio: "III",
    metricBadge: "Stage 1 · 0.942 F1 · 9 classes",
    title: "Sub-Millisecond 9-Class Ghost-Aware Conformer",
  },
  {
    catalyst:
      "Couple Stage 1's event roll into a neural stem separator that eliminates metallic swirl while guaranteeing exact unity null.",
    experiment:
      "Trained an initial 6-stem Band-Split RoFormer and ran a strict diagnostic audit plus a controlled B1 Gate ablation (Dilated-Conv U-Net vs. full-resolution RoPE Time Attention) alongside a causal room-physics rewrite (make_diffuse_rir stripping 0–4 ms direct arrival).",
    finding:
      "Diagnosed 4 hidden ceilings (0–4 ms direct RIR leak, conditioning fragility, narrow kit diversity, and independent output heads) and proved via B1 Gate that global RoPE Time Attention is indispensable (−6.17 dB Hats on R4 vintage without it).",
    folio: "IV",
    metricBadge: "Physics Fix + B1 Gate Ablation",
    title: "Diagnostic Audit, Causal Room Physics & B1 Gate",
  },
  {
    catalyst:
      "Push beyond independent 6-stem mask decoding to native 8-stem isolation (splitting Toms and Clap / Perc out of Ride / Crash) with genuine inter-stem competition.",
    experiment:
      "Engineered a clean-room U-Net Bottleneck De-Mix Band-Split RoFormer with Frequency-Indexed Stereo RoPE (FIS-RoPE) and ran a head-to-head equal-budget architecture gate (v3-B 9.53M De-Mix vs. v3-A 11.57M Scaled RoFormer control) on local M4 Studio MPS (0.00 cloud units).",
    finding:
      "De-Mix swept the controlled gate 6-for-6 across R1–R6 (+1.16 to +1.81 dB over the larger control, −12.5 dB cleaner silent-stem leak) with 18% fewer parameters.",
    folio: "V",
    metricBadge: "De-Mix Gate · 6-for-6 Sweep · 0.00 units",
    title: "Clean-Room 8-Stem U-Net De-Mix & FIS-RoPE Gate",
  },
  {
    catalyst:
      "Scale De-Mix to full convergence across 313 clean kits (including live multi-mic DrumGizmo rooms), add track-level timbre locking, and ship zero-ML-runtime C++20 binaries.",
    experiment:
      "Warm-started De-Mix + Global Kit Fingerprint (9.56M) on Colab NVIDIA L4 for 40 epochs (61,440 unique breaks, 20.47 units / $0 out of pocket), then built the BBM2 hybrid int8/fp16 format (23.83 MB) and native C++20 runtime powering both breakbone-cli and the 9-bus Breakbone DAW plugin.",
    finding:
      "Reached +8.81 dB on R3 10-Kit Studio (+3.12 dB over independent RoFormer), +6.75 dB on 174 BPM Neuro, +6.38 dB on Vintage, and +5.70 dB across all 8 native stems (−47.9 dB silent leak, 94.9–111.3 dB PyTorch↔C++20 bit-parity, −138.3 dB unity null, 7.4× RT on M4 CPU).",
    folio: "VI",
    metricBadge: "Shipping · +8.81 dB R3 · 23.83 MB BBM2",
    title: "Full 8-Stem Convergence, BBM2 & Native C++20 Ship",
  },
] as const;

export interface PipelineStep {
  readonly id: string;
  readonly roman: string;
  readonly title: string;
  readonly tensorShape: string;
  readonly summary: string;
  readonly detail: string;
  readonly costNote: string;
}

export const PIPELINE_STEPS: readonly PipelineStep[] = [
  {
    costNote: "375 fps · 2.67 ms hop",
    detail:
      "Computes four strictly time-aligned 128-mel channels at 48 kHz: sharp transient mid (n_fft=512, 10.7 ms), tonal shell body mid (n_fft=2048, 42.7 ms), positive temporal attack flux ReLU(ΔCh0), and stereo side energy (n_fft=1024), normalized per clip for loudness invariance.",
    id: "frontend",
    roman: "I",
    summary: "4-Channel Multi-Resolution Stereo Acoustic Front-End",
    tensorShape: "(2, 192000) → (4, 128, 1500)",
    title: "Multi-Resolution Front-End",
  },
  {
    costNote: "10.21M params · 16.9 ms MPS",
    detail:
      "A 4-stage Residual SE-Conv2d stem compresses frequency (128 → 8) with zero temporal striding, feeding a 6-layer Pre-Norm Macaron Conformer (d=256, 8 heads, RoPE, k=15 depthwise conv). Parallel heads predict 9 primary drum onset classes (+ auxiliary any_snare), ±1.33 ms sub-frame offsets, and continuous velocities.",
    id: "transcribe",
    roman: "II",
    summary: "Stage 1: 9-Class Ghost-Aware Macaron Conformer",
    tensorShape: "(4, 128, 1500) → Events (t, c, v)",
    title: "9-Class Transcriber",
  },
  {
    costNote: "27 ch · Per-Band + Stem FiLM",
    detail:
      "Decoded sub-millisecond hits are rasterized onto Stage 2's 5.33 ms STFT grid across 3 decay scales per class: onset impulse, 35 ms fast attack envelope, and 160 ms resonance tail (9 × 3 = 27 channels). Factorized Per-Band FiLM modulates the shared encoder at entry and exit, and Stem-Specific FiLM gates all 8 bottleneck streams at entry and midpoint.",
    id: "conditioning",
    roman: "III",
    summary: "27-Channel Multi-Scale Event Roll & Factorized FiLM",
    tensorShape: "Events → (27, 751) → (γ, β)",
    title: "Event Conditioning Bridge",
  },
  {
    costNote: "9.56M params · 8-stem De-Mix",
    detail:
      "Partitions the 513 complex STFT bins (n_fft=1024, hop=256, |Z|^0.3 power compression) into 28 drum-tuned subbands. A 4-layer shared full-resolution encoder (D=256, 8 heads, FIS-RoPE: θ_T=10,000, θ_F=256, k=7 attack conv) feeds a 2× time- and 2× band-paired 8-stem U-Net bottleneck (14 macro-bands, D=128) where 2 joint layers of Time, Macro-Band, and 8×8 Cross-Stem Self-Attention (θ_S=32) resolve broadband transient overlaps directly, optionally conditioned by a pooled 8×128 Global Kit Fingerprint FiLM before gated full-resolution U-Net skip fusion (D=64).",
    id: "roformer",
    roman: "IV",
    summary: "Stage 2: U-Net Bottleneck De-Mix + FIS-RoPE + Global KitFP",
    tensorShape: "(751, 28, 256) → (376, 14, 8, 128) → (751, 28, 8, 64)",
    title: "De-Mix Bottleneck Trunk",
  },
  {
    costNote: "−125 to −138.7 dB unity null",
    detail:
      "Per-band decoders emit stereo complex ratio masks (2·tanh(0.5·m)), additive complex residuals (0.15·r), and softmax mixture-consistency logits W_k across all 8 stems. Projecting the complex residual back guarantees ∑_k S̃_k ≡ Z_mix identically before COLA iSTFT, packed into a 23.83 MB mixed int8/fp16 BBM2 archive (+0.003 dB drift vs. fp16, 94.9–111.3 dB PyTorch↔C++20 bit-parity).",
    id: "projection",
    roman: "V",
    summary: "Complex Masking, Exact 8-Stem Projection & BBM2 C++20",
    tensorShape: "(8, 2, 513, 751) → (8, 2, 192000)",
    title: "Exact-Null Projection & BBM2",
  },
] as const;

export interface TranscribeBenchRow {
  readonly benchmark: string;
  readonly scope: string;
  readonly highlight: boolean;
  readonly f1At20ms: string;
  readonly medErrMs: string;
  readonly kick: string;
  readonly mainSnare: string;
  readonly ghostSnare: string;
  readonly clapRim: string;
  readonly closedHat: string;
  readonly openHat: string;
  readonly rideCrash: string;
  readonly tom: string;
  readonly auxPerc: string;
}

export const TRANSCRIBE_BENCHMARKS: readonly TranscribeBenchRow[] = [
  {
    auxPerc: "—",
    benchmark: "Real Human GMD · Held-Out Drummer 8",
    clapRim: "—",
    closedHat: "0.951",
    f1At20ms: "0.9418",
    ghostSnare: "0.837",
    highlight: true,
    kick: "0.970",
    mainSnare: "0.996",
    medErrMs: "1.41",
    openHat: "0.866",
    rideCrash: "0.892",
    scope: "7-cls folded",
    tom: "0.944*",
  },
  {
    auxPerc: "—",
    benchmark: "Real Human GMD · Held-Out Drummer 8",
    clapRim: "0.788",
    closedHat: "0.951",
    f1At20ms: "0.9401",
    ghostSnare: "0.837",
    highlight: true,
    kick: "0.970",
    mainSnare: "0.996",
    medErrMs: "1.41",
    openHat: "0.866",
    rideCrash: "0.892",
    scope: "Native 9-cls",
    tom: "0.954",
  },
  {
    auxPerc: "—",
    benchmark: "Bench R3 · Zero-Shot 10-Kit Studio",
    clapRim: "—",
    closedHat: "0.895",
    f1At20ms: "0.8888",
    ghostSnare: "0.903",
    highlight: false,
    kick: "0.921",
    mainSnare: "0.968",
    medErrMs: "0.46",
    openHat: "0.844",
    rideCrash: "0.760",
    scope: "7-cls folded",
    tom: "0.769*",
  },
  {
    auxPerc: "0.787",
    benchmark: "Bench R6 · Unseen 8-Stem Studio + Vintage",
    clapRim: "0.498",
    closedHat: "0.811",
    f1At20ms: "0.7884",
    ghostSnare: "0.767",
    highlight: true,
    kick: "0.944",
    mainSnare: "0.952",
    medErrMs: "0.73",
    openHat: "0.700",
    rideCrash: "0.782",
    scope: "Native 9-cls",
    tom: "0.648",
  },
  {
    auxPerc: "—",
    benchmark: "Bench R4 · Unseen 60s/70s Vintage Tape",
    clapRim: "—",
    closedHat: "0.812",
    f1At20ms: "0.7677",
    ghostSnare: "0.707",
    highlight: false,
    kick: "0.870",
    mainSnare: "0.955",
    medErrMs: "0.53",
    openHat: "0.441",
    rideCrash: "0.775",
    scope: "7-cls folded",
    tom: "0.389*",
  },
] as const;

export interface RefineBenchRow {
  readonly benchmark: string;
  readonly model: string;
  readonly isShipping: boolean;
  readonly avg6: string;
  readonly avg6Num: number;
  readonly kick: string;
  readonly mainSnare: string;
  readonly ghostSnare: string;
  readonly hats: string;
  readonly rideTom: string;
  readonly room: string;
  readonly unityNull: string;
  readonly silentLeak: string;
}

export const REFINE_BENCHMARKS: readonly RefineBenchRow[] = [
  {
    avg6: "+1.37",
    avg6Num: 1.37,
    benchmark: "R1 · Unseen Clean (36 clips)",
    ghostSnare: "+1.87",
    hats: "−0.16",
    isShipping: false,
    kick: "+1.22",
    mainSnare: "+9.58",
    model: "B1 Gate · 7.1M Conv-UNet",
    rideTom: "+0.96",
    room: "−5.28",
    silentLeak: "−33.9 dB",
    unityNull: "−125.1 dB",
  },
  {
    avg6: "+2.95",
    avg6Num: 2.95,
    benchmark: "R1 · Unseen Clean (36 clips)",
    ghostSnare: "+1.62",
    hats: "+2.26",
    isShipping: false,
    kick: "+6.72",
    mainSnare: "+9.77",
    model: "Prior Baseline · 6.94M Indep. RoFormer",
    rideTom: "+2.92",
    room: "−5.59",
    silentLeak: "−31.5 dB",
    unityNull: "−125.1 dB",
  },
  {
    avg6: "+5.67",
    avg6Num: 5.67,
    benchmark: "R1 · Unseen Clean (36 clips)",
    ghostSnare: "+5.96",
    hats: "+7.22",
    isShipping: true,
    kick: "+8.52",
    mainSnare: "+11.75",
    model: "Breakbone · 9.56M De-Mix + FIS-RoPE",
    rideTom: "+5.89",
    room: "−5.33",
    silentLeak: "−33.5 dB",
    unityNull: "−125.2 dB",
  },
  {
    avg6: "+2.18",
    avg6Num: 2.18,
    benchmark: "R2 · Unseen 174 Neuro (36 clips)",
    ghostSnare: "+3.99",
    hats: "−0.72",
    isShipping: false,
    kick: "+4.92",
    mainSnare: "+8.43",
    model: "B1 Gate · 7.1M Conv-UNet",
    rideTom: "−5.52",
    room: "+1.95",
    silentLeak: "−30.0 dB",
    unityNull: "−124.5 dB",
  },
  {
    avg6: "+3.65",
    avg6Num: 3.65,
    benchmark: "R2 · Unseen 174 Neuro (36 clips)",
    ghostSnare: "+4.96",
    hats: "+1.92",
    isShipping: false,
    kick: "+8.08",
    mainSnare: "+8.58",
    model: "Prior Baseline · 6.94M Indep. RoFormer",
    rideTom: "−2.51",
    room: "+0.84",
    silentLeak: "−27.9 dB",
    unityNull: "−124.4 dB",
  },
  {
    avg6: "+6.75",
    avg6Num: 6.75,
    benchmark: "R2 · Unseen 174 Neuro (36 clips)",
    ghostSnare: "+7.05",
    hats: "+4.31",
    isShipping: true,
    kick: "+10.92",
    mainSnare: "+10.81",
    model: "Breakbone · 9.56M De-Mix + FIS-RoPE",
    rideTom: "+4.36",
    room: "+3.03",
    silentLeak: "−38.9 dB",
    unityNull: "−124.5 dB",
  },
  {
    avg6: "+4.65",
    avg6Num: 4.65,
    benchmark: "R3 · Unseen 10-Kit Studio (30 clips)",
    ghostSnare: "+3.06",
    hats: "+0.48",
    isShipping: false,
    kick: "+9.76",
    mainSnare: "+11.35",
    model: "B1 Gate · 7.1M Conv-UNet",
    rideTom: "+3.46",
    room: "−0.24",
    silentLeak: "−40.5 dB",
    unityNull: "−124.5 dB",
  },
  {
    avg6: "+5.69",
    avg6Num: 5.69,
    benchmark: "R3 · Unseen 10-Kit Studio (30 clips)",
    ghostSnare: "+5.20",
    hats: "+4.50",
    isShipping: false,
    kick: "+10.36",
    mainSnare: "+10.53",
    model: "Prior Baseline · 6.94M Indep. RoFormer",
    rideTom: "+3.57",
    room: "+0.01",
    silentLeak: "−39.8 dB",
    unityNull: "−124.6 dB",
  },
  {
    avg6: "+8.81",
    avg6Num: 8.81,
    benchmark: "R3 · Unseen 10-Kit Studio (30 clips)",
    ghostSnare: "+7.94",
    hats: "+6.68",
    isShipping: true,
    kick: "+12.71",
    mainSnare: "+13.07",
    model: "Breakbone · 9.56M De-Mix + FIS-RoPE",
    rideTom: "+11.54",
    room: "+0.91",
    silentLeak: "−41.2 dB",
    unityNull: "−124.6 dB",
  },
  {
    avg6: "+2.94",
    avg6Num: 2.94,
    benchmark: "R4 · Unseen 60s/70s Vintage (24 clips)",
    ghostSnare: "+4.17",
    hats: "−1.18",
    isShipping: false,
    kick: "+2.09",
    mainSnare: "+10.42",
    model: "B1 Gate · 7.1M Conv-UNet",
    rideTom: "+1.00",
    room: "+1.11",
    silentLeak: "−37.8 dB",
    unityNull: "−124.9 dB",
  },
  {
    avg6: "+5.91",
    avg6Num: 5.91,
    benchmark: "R4 · Unseen 60s/70s Vintage (24 clips)",
    ghostSnare: "+5.67",
    hats: "+4.99",
    isShipping: false,
    kick: "+7.71",
    mainSnare: "+10.74",
    model: "Prior Baseline · 6.94M Indep. RoFormer",
    rideTom: "+5.44",
    room: "+0.91",
    silentLeak: "−39.7 dB",
    unityNull: "−125.0 dB",
  },
  {
    avg6: "+6.38",
    avg6Num: 6.38,
    benchmark: "R4 · Unseen 60s/70s Vintage (24 clips)",
    ghostSnare: "+6.95",
    hats: "+5.98",
    isShipping: true,
    kick: "+7.93",
    mainSnare: "+10.91",
    model: "Breakbone · 9.56M De-Mix + FIS-RoPE",
    rideTom: "+5.10",
    room: "+1.44",
    silentLeak: "−25.0 dB",
    unityNull: "−124.9 dB",
  },
] as const;

export interface Native8StemRow {
  readonly benchmark: string;
  readonly highlight: boolean;
  readonly avg8: string;
  readonly kick: string;
  readonly mainSnare: string;
  readonly ghostSnare: string;
  readonly hats: string;
  readonly rideCrash: string;
  readonly toms: string;
  readonly clapPerc: string;
  readonly room: string;
  readonly unityNull: string;
  readonly silentLeak: string;
}

export const NATIVE_8STEM_BENCHMARKS: readonly Native8StemRow[] = [
  {
    avg8: "+5.70",
    benchmark: "R6 · Unseen 8-Stem Combined (36 clips)",
    clapPerc: "+3.32",
    ghostSnare: "+5.45",
    hats: "+2.14",
    highlight: true,
    kick: "+10.50",
    mainSnare: "+9.41",
    rideCrash: "+9.26",
    room: "+0.06",
    silentLeak: "−47.9 dB",
    toms: "+5.43",
    unityNull: "−125.6 dB",
  },
  {
    avg8: "+4.87",
    benchmark: "↳ R6 Studio 8-Stem (18 clips)",
    clapPerc: "+0.88",
    ghostSnare: "+4.99",
    hats: "−0.14",
    highlight: false,
    kick: "+9.53",
    mainSnare: "+8.78",
    rideCrash: "+7.68",
    room: "−0.09",
    silentLeak: "—",
    toms: "+7.34",
    unityNull: "−125.6 dB",
  },
  {
    avg8: "+5.94",
    benchmark: "↳ R6 Vintage Tape 8-Stem (18 clips)",
    clapPerc: "+3.65",
    ghostSnare: "+5.57",
    hats: "+4.65",
    highlight: false,
    kick: "+10.81",
    mainSnare: "+9.69",
    rideCrash: "+10.36",
    room: "+1.01",
    silentLeak: "—",
    toms: "+1.77",
    unityNull: "−125.6 dB",
  },
  {
    avg8: "+3.70",
    benchmark: "R5 · 32 s Long-Form OLA + KitFP (12 tracks)",
    clapPerc: "+3.20",
    ghostSnare: "+1.32",
    hats: "+2.48",
    highlight: true,
    kick: "+10.29",
    mainSnare: "+5.03",
    rideCrash: "+2.40",
    room: "−1.49",
    silentLeak: "—",
    toms: "+6.38",
    unityNull: "−125.9 dB",
  },
  {
    avg8: "+1.79",
    benchmark: "↳ R5 Breakdown Section (16–22 s)",
    clapPerc: "+3.04",
    ghostSnare: "+3.16",
    hats: "+3.42",
    highlight: false,
    kick: "+9.66",
    mainSnare: "+5.43",
    rideCrash: "+5.23",
    room: "−0.43",
    silentLeak: "—",
    toms: "−0.23",
    unityNull: "−125.9 dB",
  },
] as const;

export interface GateAblationRow {
  readonly benchmark: string;
  readonly controlScore: string;
  readonly demixScore: string;
  readonly deltaLabel: string;
  readonly deltaNumeric: number;
  readonly note: string;
}

export const GATE_ABLATION: readonly GateAblationRow[] = [
  {
    benchmark: "R1 · Unseen Clean (6-stem)",
    controlScore: "+1.79 dB",
    deltaLabel: "+1.81 dB",
    deltaNumeric: 1.81,
    demixScore: "+3.60 dB",
    note: "Largest clean-kit margin at identical 16-epoch budget",
  },
  {
    benchmark: "R4 · Unseen Vintage (6-stem)",
    controlScore: "+2.24 dB",
    deltaLabel: "+1.62 dB",
    deltaNumeric: 1.62,
    demixScore: "+3.86 dB",
    note: "Hats jumped −0.51 → +3.76 dB under narrow-stereo tape",
  },
  {
    benchmark: "R2 · Unseen 174 Neuro (6-stem)",
    controlScore: "+2.26 dB",
    deltaLabel: "+1.46 dB",
    deltaNumeric: 1.46,
    demixScore: "+3.72 dB",
    note: "Cleaner transient separation under bus saturation",
  },
  {
    benchmark: "R3 · 10-Kit Zero-Shot Studio",
    controlScore: "+5.25 dB",
    deltaLabel: "+1.42 dB",
    deltaNumeric: 1.42,
    demixScore: "+6.67 dB",
    note: "Consistent win across unseen multi-mic studio rooms",
  },
  {
    benchmark: "R5 · 32 s Long-Form OLA",
    controlScore: "−1.29 dB",
    deltaLabel: "+1.24 dB",
    deltaNumeric: 1.24,
    demixScore: "−0.05 dB",
    note: "Before adding sparse breakdown slices (+3.70 dB final)",
  },
  {
    benchmark: "R6 · Native 8-Stem Combined",
    controlScore: "+2.20 dB",
    deltaLabel: "+1.16 dB",
    deltaNumeric: 1.16,
    demixScore: "+3.36 dB",
    note: "Silent-stem leak dropped −31.7 → −44.2 dB (−12.5 dB)",
  },
] as const;

export interface RuntimeRow {
  readonly system: string;
  readonly isShipping: boolean;
  readonly params: string;
  readonly footprint: string;
  readonly mpsTime: string;
  readonly cpuTime: string;
  readonly notes: string;
}

export const RUNTIME_BENCHMARKS: readonly RuntimeRow[] = [
  {
    cpuTime: "—",
    footprint: "0 MB (0 ML)",
    isShipping: false,
    mpsTime: "8,900 ms",
    notes: "1.0× baseline · untyped atoms, metallic swirl",
    params: "0",
    system: "Proof 1 · Stereo IS-NMFD",
  },
  {
    cpuTime: "1.85 s (4t PyTorch)",
    footprint: "32.2 MB fp16",
    isShipping: false,
    mpsTime: "61.4 ms",
    notes: "Discarded · −6.17 dB Hats on R4 without global RoPE",
    params: "16.01M",
    system: "B1 Gate · Conv-UNet Ablation",
  },
  {
    cpuTime: "28.5 s (PyTorch FP32)",
    footprint: "40.2 MB fp16",
    isShipping: false,
    mpsTime: "151.7 ms (26.4× RT)",
    notes: "32 s full track in 2.06 s (15.5× RT) on Apple MPS",
    params: "19.77M",
    system: "Breakbone 8-Stem · PyTorch Reference",
  },
  {
    cpuTime: "1.16 s / 4 s (3.5× RT) · 7.46 s / 55 s (7.4× RT)",
    footprint: "23.83 MB BBM2 (int8/fp16)",
    isShipping: true,
    mpsTime: "CPU-only native C++20",
    notes: "+0.003 dB quant drift · 94.9–111.3 dB PyTorch parity",
    params: "19.77M",
    system: "Breakbone · Shipping C++20 CLI & Plugin",
  },
] as const;

export interface ComputeRow {
  readonly job: string;
  readonly hardware: string;
  readonly volume: string;
  readonly units: string;
  readonly cost: string;
}

export const COMPUTE_LEDGER: readonly ComputeRow[] = [
  {
    cost: "$0",
    hardware: "Local Apple M4 Studio MPS",
    job: "Stage 1 · 9-Class Conformer (36 ep)",
    units: "0.00",
    volume: "46,080 unique breaks · 56m 49s",
  },
  {
    cost: "$0",
    hardware: "Local Apple M4 Studio MPS",
    job: "Controlled Gate · Control (11.57M) vs. De-Mix (9.53M)",
    units: "0.00",
    volume: "2 × 16 ep × 640 breaks (equal seed)",
  },
  {
    cost: "$0",
    hardware: "Colab NVIDIA L4 (included quota)",
    job: "Stage 2 · Final 8-Stem De-Mix + KitFP (40 ep)",
    units: "20.47",
    volume: "51,200 new breaks (61,440 total)",
  },
  {
    cost: "$0",
    hardware: "Aborted GPU provisioning attempts",
    job: "Cloud Provisioning Overhead",
    units: "1.85",
    volume: "Failed A100/L4 allocations before M4 fallback & L4 run",
  },
  {
    cost: "$0",
    hardware: "Local M4 Studio + Included Colab Quota",
    job: "Total Shipping Model Training Spend",
    units: "22.32",
    volume: "1,047.59 → 1,025.27 included units (1,025.27 untouched)",
  },
] as const;

export const PAPER_LINKS = {
  browserDemo: "https://huggingface.co/spaces/seandearnaley/breakbone",
  cliRepo: "https://github.com/human-being-audio/breakbone-cli",
  credits:
    "https://github.com/human-being-audio/breakbone-cli/blob/main/CREDITS.md",
  deformerArxiv: "https://arxiv.org/abs/2612.27220",
  deformerRepo: "https://github.com/facebookresearch/DeFormer",
  hfWeights: "https://huggingface.co/seandearnaley/breakbone",
  modelSha256:
    "941ac7115d2669192bbe5d01b0c274b339b74dbb897ed3c612a4cb8924b6e099",
  studioHome: "https://humanbeingaudio.com",
} as const;

export const BIBTEX = `@misc{breakbone2026,
  title         = {Breakbone: Event-Conditioned Exact-Null 8-Stem Neural Drum Break Decompilation},
  author        = {Dearnaley, Sean and {Gemini Neon (Extra High Reasoning)}},
  year          = {2026},
  month         = dec,
  publisher     = {Human Being Audio},
  howpublished  = {\\url{https://humanbeingaudio.com/research/breakbone}},
  note          = {Sole developer Sean Dearnaley (Human Being Audio) with AI-conducted research, Clean-Room U-Net Bottleneck De-Mix + FIS-RoPE architecture, C++20 runtime (breakbone-cli), and manuscript authored by Gemini Neon (Extra High Reasoning)}
}`;
