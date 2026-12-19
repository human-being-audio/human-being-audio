export type StemKey =
  | "kick"
  | "main-snare"
  | "ghost-snare"
  | "hats"
  | "ride-perc"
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
    role: "Primary accented backbeats, rimshots, and full shell/wire crack",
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
    key: "ride-perc",
    label: "Ride / Perc",
    role: "Rides, crashes, pitched toms, tambourines, and auxiliary percussion",
    short: "RT",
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
  readonly id: "r1-clean" | "r2-neuro" | "r4-vintage";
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
  readonly stemSisdrDb: Readonly<Record<StemKey, number>>;
}

export type AudioDemo = StudioMixerDemo | EvalCompareDemo;

const AUDIO_BASE = "/research/breakbone/audio";

const stemFiles = (
  dir: string,
  prefix = ""
): Readonly<Record<StemKey, string>> => ({
  "ghost-snare": `${AUDIO_BASE}/${dir}/${prefix}ghost-snare.flac`,
  hats: `${AUDIO_BASE}/${dir}/${prefix}hats.flac`,
  kick: `${AUDIO_BASE}/${dir}/${prefix}kick.flac`,
  "main-snare": `${AUDIO_BASE}/${dir}/${prefix}main-snare.flac`,
  "ride-perc": `${AUDIO_BASE}/${dir}/${prefix}ride-perc.flac`,
  room: `${AUDIO_BASE}/${dir}/${prefix}room.flac`,
});

export const AUDIO_DEMOS: readonly AudioDemo[] = [
  {
    detectedEvents: 95,
    durationSec: 5.52,
    id: "unseen-174-break",
    kind: "mixer",
    mixSrc: `${AUDIO_BASE}/unseen-174-break/mix.flac`,
    provenance: "Held-out CC0 acoustic kit · Zero-Oracle v2 · 48 kHz stereo",
    stems: stemFiles("unseen-174-break"),
    subtitle:
      "Solo, mute, or sum all 6 isolated stems live, then audition zero-bleed musical transformations built directly on the decompiled break.",
    title: "174 BPM Breakbeat — 6-Stem Mixer & Musical Edits",
    transforms: [
      {
        id: "snare-up",
        label: "Snare +4 st (STN)",
        summary:
          "Main snare body shifted up 4 semitones while cymbals, kick, ghost shuffle, and room remain pitch-locked.",
        src: `${AUDIO_BASE}/unseen-174-break/snare-up.flac`,
      },
      {
        id: "snare-down",
        label: "Snare −4 st (STN)",
        summary:
          "Main snare pitched down into a deeper neuro weight with zero pitch artifacts on overlapping rides.",
        src: `${AUDIO_BASE}/unseen-174-break/snare-down.flac`,
      },
      {
        id: "ghost-rescue",
        label: "Ghost Rescue (ADAA2)",
        summary:
          "Quiet ghost-snare taps boosted and asymmetrically clipped forward without altering the main backbeat.",
        src: `${AUDIO_BASE}/unseen-174-break/ghost-rescue.flac`,
      },
      {
        id: "kick-swap",
        label: "Sub-Kick Swap",
        summary:
          "Acoustic kick replaced by a phase-locked modern sub-kick while preserving the original kit room glue.",
        src: `${AUDIO_BASE}/unseen-174-break/kick-swap.flac`,
      },
    ],
    unityNullDb: -106.9,
  },
  {
    avgSisdrDb: 4.75,
    benchmarkCode: "Bench R1",
    detectedEvents: 49,
    durationSec: 4,
    estStems: stemFiles("r1-clean", "bb-"),
    evalIndex: 21,
    id: "r1-clean",
    kind: "compare",
    mixSrc: `${AUDIO_BASE}/r1-clean/mix.flac`,
    provenance:
      "Held-out CC0 kit · Shipping C++20 breakbone-cli + Breakbone-v2.bbm",
    refStems: stemFiles("r1-clean", "ref-"),
    stemSisdrDb: {
      "ghost-snare": 6.37,
      hats: -1.5,
      kick: 5.36,
      "main-snare": 13.45,
      "ride-perc": 7.76,
      room: -2.95,
    },
    subtitle:
      "Playhead-preserving A/B between clean ground-truth stems and unedited zero-oracle C++20 output (including rough edges on sparse hats and quiet room).",
    title: "Unseen Clean Studio Kit (Bench R1, Clip #21)",
    unityNullDb: -137.4,
  },
  {
    avgSisdrDb: 5.14,
    benchmarkCode: "Bench R2",
    detectedEvents: 67,
    durationSec: 4,
    estStems: stemFiles("r2-neuro", "bb-"),
    evalIndex: 26,
    id: "r2-neuro",
    kind: "compare",
    mixSrc: `${AUDIO_BASE}/r2-neuro/mix.flac`,
    provenance:
      "Held-out CC0 kit · 174 BPM varispeed + slammed bus · C++20 breakbone-cli",
    refStems: stemFiles("r2-neuro", "ref-"),
    stemSisdrDb: {
      "ghost-snare": 5.47,
      hats: 3.55,
      kick: 9.44,
      "main-snare": 9.98,
      "ride-perc": -4.23,
      room: 6.6,
    },
    subtitle:
      "Dense 174 BPM break pushed through nonlinear bus saturation and compression, separated zero-oracle with −137.7 dB exact unity null.",
    title: "174 BPM Neuro-Slammed Break (Bench R2, Clip #26)",
    unityNullDb: -137.7,
  },
  {
    avgSisdrDb: 4.38,
    benchmarkCode: "Bench R4",
    detectedEvents: 69,
    durationSec: 4,
    estStems: stemFiles("r4-vintage", "bb-"),
    evalIndex: 12,
    id: "r4-vintage",
    kind: "compare",
    mixSrc: `${AUDIO_BASE}/r4-vintage/mix.flac`,
    provenance:
      "Held-out CC0 kit · 60s/70s narrow-stereo tape chain · C++20 breakbone-cli",
    refStems: stemFiles("r4-vintage", "ref-"),
    stemSisdrDb: {
      "ghost-snare": 7.21,
      hats: 3.03,
      kick: 8.7,
      "main-snare": 7,
      "ride-perc": 5.49,
      room: -5.15,
    },
    subtitle:
      "Narrow-image tape-saturated vintage breakbeat domain test showing clean separation of ghost shuffles (+7.21 dB), kick (+8.70 dB), and rides (+5.49 dB).",
    title: "60s/70s Vintage Tape Break (Bench R4, Clip #12)",
    unityNullDb: -138.4,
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
      "Founder zeroed in exclusively on Breakbone, insisting on zero compromises in separation quality, strict commercial data provenance, and realistic compute economics before writing a single plugin line.",
    folio: "I",
    metricBadge: "Origin · Dec 18, 01:38 UTC",
    title: "Inception & Rule Zero Selection",
  },
  {
    catalyst:
      "Can pure unsupervised DSP prove the musical workflow before spending GPU time?",
    experiment:
      "Built three zero-ML stereo Itakura–Saito NMFD solvers on Apple Silicon MPS and auditioned snare retuning, ghost rescue, and kick swapping on both CC0 multi-mic truth and 174 BPM vintage breaks.",
    finding:
      "Proved the producer workflow works audibly with −170 dB unity null — and exposed the hard ceiling of unsupervised math: 8.9 s runtime, anonymous untyped layers, metallic phase swirl, and transient bleed on overlapping hits.",
    folio: "II",
    metricBadge: "Proof 1 · 0 ML weights · 8.9 s",
    title: "Proof 1 — Unsupervised Stereo IS-NMFD",
  },
  {
    catalyst:
      "Replace anonymous NMFD atoms with sub-millisecond neural drum event localization that explicitly separates main backbeats from quiet ghost shuffles.",
    experiment:
      "Scanned and curated a 100% commercially clean CC0 / CC BY 4.0 corpus (zero commercial libraries) and trained Breakbone-Transcribe v1 (Macaron Conformer, 2.67 ms hop, zero temporal downsampling) on included Google Colab Ultra GPUs.",
    finding:
      "Achieved 0.945 global F1 @ 20 ms on strictly drummer-disjoint real human GMD audio (0.80 ms median timing error at 174 BPM) in 12.4 ms on MPS / 96.4 ms on CPU.",
    folio: "III",
    metricBadge: "Proof 2 · 0.945 F1 · 12.4 ms MPS",
    title: "Proof 2 — Sub-Millisecond Ghost-Aware Conformer",
  },
  {
    catalyst:
      "Couple Stage 1's event roll into a neural stem refiner that eliminates NMFD's metallic swirl while guaranteeing exact unity null.",
    experiment:
      "Trained Breakbone-Refine v1 (11.1M-param Band-Split RoFormer, 45,056 unique 4 s stereo breaks, 12.41 Colab units) with complex mixture-consistent projection.",
    finding:
      "Delivered an 87× speedup (102.3 ms MPS) and +5.9 to +9.6 dB SI-SDR over blind separation — but diagnostic inspection exposed 4 blockers: a 0–4 ms direct-arrival synthetic room RIR leak, a 1.4–3.7 dB zero-oracle gap, a 26.95 s default CPU wall, and narrow kit diversity.",
    folio: "IV",
    metricBadge: "Proof 3 v1 · 102 ms MPS · 4 blockers found",
    title: "Proof 3 (v1) — First Neural Refiner & Diagnostic Audit",
  },
  {
    catalyst:
      "Founder pushed for Option B (the thorough physics + data + architecture fix) rather than patching around v1's ceilings — while keeping compute inside included Colab units.",
    experiment:
      "Fixed room physics (make_diffuse_rir stripping 0–4 ms direct arrival), expanded to 126 kit-disjoint train kits, added 30% conditioning dropout + cross-class swap augmentation, and ran controlled B1 Gate ablation (Dilated-Conv U-Net vs. full-res Compact RoFormer).",
    finding:
      "B1 Gate proved global RoPE Time Attention is indispensable (−4.66 dB Hats, −2.97 dB R4 vintage without it). Breakbone v2 (6.94M Compact RoFormer) beat v1 decisively on unseen studio (+5.69 dB) and vintage (+5.91 dB, 0.21 dB from perfect-MIDI oracle) at 76.6 ms MPS / 3.43 s CPU — total Option B spend: 20.36 units ($0 out of pocket).",
    folio: "V",
    metricBadge: "Option B / v2 · +5.91 dB R4 · 20.36 units",
    title: "The v2 Pivot — Physics Fix, B1 Ablation & Compact RoFormer",
  },
  {
    catalyst:
      "Ship real DAW plugin and standalone CLI tools without Python, PyTorch, or heavy external ML runtimes, and chart the path beyond 6 stems.",
    experiment:
      "Engineered the BBM1 hybrid quantization format (20.72 MB, 0.00 dB loss vs. fp32), a zero-ML-runtime C++20 inference engine (Apple Accelerate / AVX2+FMA, 15.4× realtime on M4 Studio CPU), multi-out DAW plugin, breakbone-cli, and a clean-room v3 8-stem De-Mix plan informed by Meta FAIR's DeFormer.",
    finding:
      "Full 3-minute stereo drum tracks decompile in ~11.7 s on CPU with −136 dB native unity null; open-access v2 CLI and Hugging Face weights are live while v3 research begins.",
    folio: "VI",
    metricBadge: "Productization · 20.72 MB · 15.4× RT C++20",
    title: "C++20 Runtime, Quantization & The v3 Frontier",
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
    costNote: "8.69M params · 114 ms CPU",
    detail:
      "A 4-stage Residual SE-Conv2d stem compresses frequency (128 → 8) with zero temporal striding, feeding a 5-layer Pre-Norm Macaron Conformer (d=256, 8 heads, RoPE, k=15 depthwise conv). Parallel heads predict 7 drum onset probabilities (+ auxiliary any_snare), ±1.33 ms sub-frame offsets, and continuous velocities.",
    id: "transcribe",
    roman: "II",
    summary: "Stage 1: Breakbone-Transcribe v2 (Macaron Conformer)",
    tensorShape: "(4, 128, 1500) → Events (t, c, v)",
    title: "Ghost-Aware Transcriber",
  },
  {
    costNote: "21 ch · 3-depth FiLM",
    detail:
      "Decoded sub-millisecond hits are rasterized onto Stage 2's 5.33 ms STFT grid across 3 decay scales per class: onset impulse, 35 ms fast attack envelope, and 160 ms resonance tail (7 × 3 = 21 channels). Factorized Per-Band FiLM modulates hidden states at entry, mid-stack, and pre-decoder.",
    id: "conditioning",
    roman: "III",
    summary: "Multi-Scale Event Roll & Factorized Per-Band FiLM",
    tensorShape: "Events → (21, 751) → (γ, β)",
    title: "Event Conditioning Bridge",
  },
  {
    costNote: "6.94M params · 24 drum bands",
    detail:
      "Partitions the 513 complex STFT bins (n_fft=1024, hop=256, |Z|^0.3 power compression) into 24 acoustically tuned drum subbands (94 Hz sub-kick resolution up to 24 kHz cymbal air). Six dual-axis RoFormer layers (D=160, 5 heads, SwiGLU 1.5×) alternate global RoPE Time Attention + k=7 attack conv with 24×24 Frequency Band Attention at full 5.33 ms resolution.",
    id: "roformer",
    roman: "IV",
    summary: "Stage 2: Compact Band-Split RoFormer (Full Resolution)",
    tensorShape: "(2, 513, 751) → (751, 24, 160)",
    title: "Dual-Axis Band-Split Trunk",
  },
  {
    costNote: "−125 to −138.6 dB unity null",
    detail:
      "Per-band decoders emit stereo complex ratio masks (2·tanh), additive complex residuals (0.25·r), and softmax mixture-consistency logits W_k across all 6 stems. Projecting the complex residual back across stems guarantees ∑_k S̃_k ≡ Z_mix identically before COLA iSTFT, exported into a 20.72 MB int8/fp16 BBM1 archive for native C++20.",
    id: "projection",
    roman: "V",
    summary: "Complex Masking, Exact Mixture-Consistent Projection & BBM1",
    tensorShape: "(6, 2, 513, 751) → (6, 2, 192000)",
    title: "Exact-Null Projection & C++20",
  },
] as const;

export interface TranscribeBenchRow {
  readonly benchmark: string;
  readonly model: string;
  readonly isV2: boolean;
  readonly f1At5ms: string;
  readonly f1At20ms: string;
  readonly medErrMs: string;
  readonly kick: string;
  readonly mainSnare: string;
  readonly ghostSnare: string;
  readonly closedHat: string;
  readonly openHat: string;
  readonly rideCrash: string;
  readonly tomPerc: string;
}

export const TRANSCRIBE_BENCHMARKS: readonly TranscribeBenchRow[] = [
  {
    benchmark: "Bench A · Unseen Clean",
    closedHat: "0.792",
    f1At5ms: "0.740",
    f1At20ms: "0.770",
    ghostSnare: "0.792",
    isV2: false,
    kick: "0.913",
    mainSnare: "0.935",
    medErrMs: "0.55",
    model: "v1 (7.17M)",
    openHat: "0.326",
    rideCrash: "0.692",
    tomPerc: "0.511",
  },
  {
    benchmark: "Bench A · Unseen Clean",
    closedHat: "0.818",
    f1At5ms: "0.783 (+4.3%)",
    f1At20ms: "0.808 (+3.8%)",
    ghostSnare: "0.842",
    isV2: true,
    kick: "0.928",
    mainSnare: "0.916",
    medErrMs: "0.50",
    model: "v2 (8.69M)",
    openHat: "0.403",
    rideCrash: "0.824",
    tomPerc: "0.611",
  },
  {
    benchmark: "Bench B · Unseen 174 Neuro",
    closedHat: "0.743",
    f1At5ms: "0.734",
    f1At20ms: "0.758",
    ghostSnare: "0.784",
    isV2: false,
    kick: "0.889",
    mainSnare: "0.914",
    medErrMs: "0.60",
    model: "v1 (7.17M)",
    openHat: "0.408",
    rideCrash: "0.737",
    tomPerc: "0.527",
  },
  {
    benchmark: "Bench B · Unseen 174 Neuro",
    closedHat: "0.795",
    f1At5ms: "0.772 (+3.8%)",
    f1At20ms: "0.795 (+3.7%)",
    ghostSnare: "0.781",
    isV2: true,
    kick: "0.888",
    mainSnare: "0.922",
    medErrMs: "0.53",
    model: "v2 (8.69M)",
    openHat: "0.500",
    rideCrash: "0.898",
    tomPerc: "0.529",
  },
  {
    benchmark: "Bench R3 · Zero-Shot 10-Kit Studio",
    closedHat: "0.867",
    f1At5ms: "0.837",
    f1At20ms: "0.854",
    ghostSnare: "0.785",
    isV2: false,
    kick: "0.962",
    mainSnare: "0.923",
    medErrMs: "0.53",
    model: "v1 (7.17M)",
    openHat: "0.714",
    rideCrash: "0.734",
    tomPerc: "0.606",
  },
  {
    benchmark: "Bench R3 · Zero-Shot 10-Kit Studio",
    closedHat: "0.887",
    f1At5ms: "0.876 (+3.9%)",
    f1At20ms: "0.891 (+3.7%)",
    ghostSnare: "0.832",
    isV2: true,
    kick: "0.963",
    mainSnare: "0.911",
    medErrMs: "0.51",
    model: "v2 (8.69M)",
    openHat: "0.873",
    rideCrash: "0.874",
    tomPerc: "0.615",
  },
  {
    benchmark: "Bench R4 · Unseen 60s/70s Vintage",
    closedHat: "0.749",
    f1At5ms: "0.713",
    f1At20ms: "0.749",
    ghostSnare: "0.746",
    isV2: false,
    kick: "0.880",
    mainSnare: "0.921",
    medErrMs: "0.71",
    model: "v1 (7.17M)",
    openHat: "0.242",
    rideCrash: "0.743",
    tomPerc: "0.415",
  },
  {
    benchmark: "Bench R4 · Unseen 60s/70s Vintage",
    closedHat: "0.833",
    f1At5ms: "0.798 (+8.5%)",
    f1At20ms: "0.835 (+8.6%)",
    ghostSnare: "0.790",
    isV2: true,
    kick: "0.911",
    mainSnare: "0.962",
    medErrMs: "0.61",
    model: "v2 (8.69M)",
    openHat: "0.400",
    rideCrash: "0.899",
    tomPerc: "0.509",
  },
  {
    benchmark: "Real Human GMD · Held-Out Native (60 clips)",
    closedHat: "0.962",
    f1At5ms: "0.791",
    f1At20ms: "0.945",
    ghostSnare: "0.857",
    isV2: true,
    kick: "0.975",
    mainSnare: "0.982",
    medErrMs: "1.12",
    model: "v2 (8.69M)",
    openHat: "0.900",
    rideCrash: "0.919",
    tomPerc: "0.877",
  },
  {
    benchmark: "Real Human GMD · Held-Out 174 Neuro (57 clips)",
    closedHat: "0.917",
    f1At5ms: "0.867",
    f1At20ms: "0.919",
    ghostSnare: "0.765",
    isV2: true,
    kick: "0.956",
    mainSnare: "0.982",
    medErrMs: "0.86",
    model: "v2 (8.69M)",
    openHat: "0.803",
    rideCrash: "0.927",
    tomPerc: "0.910",
  },
] as const;

export interface RefineBenchRow {
  readonly benchmark: string;
  readonly model: string;
  readonly isV2: boolean;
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
    avg6: "+2.67",
    avg6Num: 2.67,
    benchmark: "R1 · Unseen Clean (36 clips)",
    ghostSnare: "+2.68",
    hats: "+4.29",
    isV2: false,
    kick: "+2.49",
    mainSnare: "+11.43",
    model: "v1 · 11.1M RoFormer",
    rideTom: "+1.26",
    room: "−6.12",
    silentLeak: "—",
    unityNull: "−125.2 dB",
  },
  {
    avg6: "+1.37",
    avg6Num: 1.37,
    benchmark: "R1 · Unseen Clean (36 clips)",
    ghostSnare: "+1.87",
    hats: "−0.16",
    isV2: false,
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
    isV2: true,
    kick: "+6.72",
    mainSnare: "+9.77",
    model: "v2 · 6.94M Compact RoFormer",
    rideTom: "+2.92",
    room: "−5.59",
    silentLeak: "−31.5 dB",
    unityNull: "−125.1 dB",
  },
  {
    avg6: "+2.78",
    avg6Num: 2.78,
    benchmark: "R2 · Unseen 174 Neuro (36 clips)",
    ghostSnare: "+4.75",
    hats: "+3.43",
    isV2: false,
    kick: "+5.90",
    mainSnare: "+8.11",
    model: "v1 · 11.1M RoFormer",
    rideTom: "−7.27",
    room: "+1.74",
    silentLeak: "—",
    unityNull: "−124.5 dB",
  },
  {
    avg6: "+2.18",
    avg6Num: 2.18,
    benchmark: "R2 · Unseen 174 Neuro (36 clips)",
    ghostSnare: "+3.99",
    hats: "−0.72",
    isV2: false,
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
    isV2: true,
    kick: "+8.08",
    mainSnare: "+8.58",
    model: "v2 · 6.94M Compact RoFormer",
    rideTom: "−2.51",
    room: "+0.84",
    silentLeak: "−27.9 dB",
    unityNull: "−124.4 dB",
  },
  {
    avg6: "+4.38",
    avg6Num: 4.38,
    benchmark: "R3 · Unseen 10-Kit Studio (30 clips)",
    ghostSnare: "+1.73",
    hats: "+2.60",
    isV2: false,
    kick: "+10.81",
    mainSnare: "+10.62",
    model: "v1 · 11.1M RoFormer",
    rideTom: "+1.49",
    room: "−0.94",
    silentLeak: "—",
    unityNull: "−124.6 dB",
  },
  {
    avg6: "+4.65",
    avg6Num: 4.65,
    benchmark: "R3 · Unseen 10-Kit Studio (30 clips)",
    ghostSnare: "+3.06",
    hats: "+0.48",
    isV2: false,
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
    isV2: true,
    kick: "+10.36",
    mainSnare: "+10.53",
    model: "v2 · 6.94M Compact RoFormer",
    rideTom: "+3.57",
    room: "+0.01",
    silentLeak: "−39.8 dB",
    unityNull: "−124.6 dB",
  },
  {
    avg6: "+4.38",
    avg6Num: 4.38,
    benchmark: "R4 · Unseen 60s/70s Vintage (24 clips)",
    ghostSnare: "+5.02",
    hats: "+2.78",
    isV2: false,
    kick: "+4.34",
    mainSnare: "+11.00",
    model: "v1 · 11.1M RoFormer",
    rideTom: "+2.67",
    room: "+0.48",
    silentLeak: "—",
    unityNull: "−125.0 dB",
  },
  {
    avg6: "+2.94",
    avg6Num: 2.94,
    benchmark: "R4 · Unseen 60s/70s Vintage (24 clips)",
    ghostSnare: "+4.17",
    hats: "−1.18",
    isV2: false,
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
    isV2: true,
    kick: "+7.71",
    mainSnare: "+10.74",
    model: "v2 · 6.94M Compact RoFormer",
    rideTom: "+5.44",
    room: "+0.91",
    silentLeak: "−39.7 dB",
    unityNull: "−125.0 dB",
  },
] as const;

export interface AblationRow {
  readonly benchmark: string;
  readonly blind: string;
  readonly zeroOracle: string;
  readonly oracle: string;
  readonly condGain: string;
  readonly remainingGap: string;
  readonly gainNumeric: number;
}

export const CONDITIONING_ABLATION: readonly AblationRow[] = [
  {
    benchmark: "Validation (24 clips)",
    blind: "−5.77 dB",
    condGain: "+9.52 dB",
    gainNumeric: 9.52,
    oracle: "+4.49 dB",
    remainingGap: "0.74 dB",
    zeroOracle: "+3.75 dB",
  },
  {
    benchmark: "R1 · Unseen Clean",
    blind: "−5.72 dB",
    condGain: "+8.67 dB",
    gainNumeric: 8.67,
    oracle: "+3.45 dB",
    remainingGap: "0.50 dB",
    zeroOracle: "+2.95 dB",
  },
  {
    benchmark: "R2 · Unseen 174 Neuro",
    blind: "−4.92 dB",
    condGain: "+8.57 dB",
    gainNumeric: 8.57,
    oracle: "+5.40 dB",
    remainingGap: "1.75 dB",
    zeroOracle: "+3.65 dB",
  },
  {
    benchmark: "R3 · Unseen 10-Kit Studio",
    blind: "−3.31 dB",
    condGain: "+9.00 dB",
    gainNumeric: 9,
    oracle: "+7.09 dB",
    remainingGap: "1.40 dB",
    zeroOracle: "+5.69 dB",
  },
  {
    benchmark: "R4 · Unseen 60s/70s Vintage",
    blind: "−4.53 dB",
    condGain: "+10.44 dB",
    gainNumeric: 10.44,
    oracle: "+6.12 dB",
    remainingGap: "0.21 dB",
    zeroOracle: "+5.91 dB",
  },
] as const;

export interface RuntimeRow {
  readonly system: string;
  readonly isShipping: boolean;
  readonly params: string;
  readonly footprint: string;
  readonly mpsTime: string;
  readonly cpuTime: string;
  readonly speedup: string;
}

export const RUNTIME_BENCHMARKS: readonly RuntimeRow[] = [
  {
    cpuTime: "—",
    footprint: "0 MB (0 ML)",
    isShipping: false,
    mpsTime: "8,900 ms",
    params: "0",
    speedup: "1.0× baseline",
    system: "Proof 1 · Stereo IS-NMFD",
  },
  {
    cpuTime: "4.88 s (26.95 s 12t)",
    footprint: "39.6 MB fp16",
    isShipping: false,
    mpsTime: "102.3 ms",
    params: "19.79M",
    speedup: "87× MPS",
    system: "Proof 3 · Breakbone v1",
  },
  {
    cpuTime: "1.85 s (4t)",
    footprint: "32.2 MB fp16",
    isShipping: false,
    mpsTime: "61.4 ms",
    params: "15.78M",
    speedup: "145× MPS (discarded)",
    system: "B1 Gate · Conv-UNet Ablation",
  },
  {
    cpuTime: "3.43 s (4t PyTorch)",
    footprint: "31.9 MB fp16",
    isShipping: false,
    mpsTime: "76.6 ms",
    params: "15.63M",
    speedup: "116× MPS · 2.6× CPU",
    system: "Breakbone v2 · PyTorch",
  },
  {
    cpuTime: "0.26 s / 4 s clip (15.4× RT)",
    footprint: "20.72 MB BBM1 (int8/fp16)",
    isShipping: true,
    mpsTime: "CPU-only native C++20",
    params: "15.63M",
    speedup: "34× faster on pure CPU · 0.00 dB quant loss",
    system: "Breakbone v2 · Shipping C++20 CLI",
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
    hardware: "Colab NVIDIA L4",
    job: "Phase B1 Gate (Conv-UNet Ablation)",
    units: "3.62",
    volume: "20 epochs × 960 breaks",
  },
  {
    cost: "$0",
    hardware: "Colab NVIDIA L4",
    job: "Stage 1 · Breakbone-Transcribe v2",
    units: "5.17",
    volume: "44 epochs × 1,920 breaks",
  },
  {
    cost: "$0",
    hardware: "Colab NVIDIA L4",
    job: "Stage 2 · Breakbone-Refine v2 (RoFormer)",
    units: "11.34",
    volume: "44 epochs × 1,280 breaks (62.6 h)",
  },
  {
    cost: "$0",
    hardware: "VM provisioning / teardown",
    job: "Overhead",
    units: "0.23",
    volume: "3 automated runs",
  },
  {
    cost: "$0",
    hardware: "Included Colab Ultra quota",
    job: "Total Breakbone v2 Option B Spend",
    units: "20.36",
    volume: "1,048.66 units left untouched",
  },
] as const;

export const PAPER_LINKS = {
  cliRepo: "https://github.com/human-being-audio/breakbone-cli",
  deformerArxiv: "https://arxiv.org/abs/2612.27220",
  deformerRepo: "https://github.com/facebookresearch/DeFormer",
  hfWeights: "https://huggingface.co/seandearnaley/breakbone",
  modelSha256:
    "4249ac40fa1fafdf1308fa2935777c8152a81cb3e06aaa6c64cf8461d16ca5ae",
  studioHome: "https://humanbeingaudio.com",
} as const;

export const BIBTEX = `@misc{breakbone2026,
  title         = {Breakbone: Event-Conditioned Exact-Null Neural Drum Break Decompilation},
  author        = {Dearnaley, Sean and {Gemini Neon (Extra High Reasoning)}},
  year          = {2026},
  month         = dec,
  publisher     = {Human Being Audio},
  howpublished  = {\\url{https://humanbeingaudio.com/research/breakbone}},
  note          = {Sole developer Sean Dearnaley (Human Being Audio) with AI-conducted research, C++20 runtime (breakbone-cli), and manuscript authored by Gemini Neon (Extra High Reasoning)}
}`;
