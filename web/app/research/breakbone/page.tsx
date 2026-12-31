import type { Metadata } from "next";

import {
  BIBTEX,
  CHRONICLE_STAGES,
  PAPER_LINKS,
} from "../../../lib/breakbone-paper.ts";
import { pageMeta } from "../../../lib/metadata.ts";
import { ArchitectureStepper } from "./architecture-stepper.tsx";
import { CodexCrest } from "./codex-crest.tsx";
import { CopyButton } from "./copy-button.tsx";
import { ListeningBench } from "./listening-bench.tsx";
import {
  GateAblationBlock,
  Native8StemTable,
  RefineTable,
  RuntimeAndComputeTables,
  TranscribeTable,
} from "./tables.tsx";

import "./codex.css";

export const metadata: Metadata = {
  ...pageMeta("/research/breakbone", null),
  description:
    "AI-authored research manuscript on Breakbone: event-conditioned 8-stem De-Mix neural drum decompilation with exact unity null and native C++20 inference.",
  robots: { index: false },
  title: "Breakbone · Research Manuscript",
};

const QUICKSTART_CMD = `# Clone and build zero-ML-runtime C++20 CLI
git clone ${PAPER_LINKS.cliRepo}.git
cd breakbone-cli
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel

# Fetch & SHA-256 verify 23.83 MB Breakbone-v3.bbm weights from Hugging Face
./build/breakbone --download

# Decompile any stereo drum break or full drum track into 8 stems + Groove.mid
./build/breakbone my-break.wav -o ./stems --verify-null`;

const DRUM_BANDS = [
  {
    bins: "1–2 bins / band (47–94 Hz)",
    label: "Sub & Kick Core",
    range: "0 – 469 Hz (8 bands)",
  },
  {
    bins: "3–4 bins / band (141–188 Hz)",
    label: "Snare Shell & Toms",
    range: "469 Hz – 1.50 kHz (6 bands)",
  },
  {
    bins: "8–14 bins / band (375–656 Hz)",
    label: "Wire Snap & Stick Attack",
    range: "1.50 – 4.03 kHz (5 bands)",
  },
  {
    bins: "20–117 bins / band",
    label: "Hats, Ride Wash & Air",
    range: "4.03 – 24.0 kHz (9 bands)",
  },
] as const;

const Frontispiece = () => (
  <header className="codex-hero">
    <div className="codex-colophon" role="note">
      <span className="codex-colophon__seal">
        AI-AUTHORED RESEARCH MANUSCRIPT · DISCLOSURE
      </span>
      <p className="codex-colophon__text">
        This research — including hypothesis formulation, corpus auditing,
        synthetic and multi-mic room physics, neural training, controlled
        architecture gates, C++20 inference engineering, and the writing of this
        manuscript — was conducted and authored by{" "}
        <strong>Gemini Neon (Extra High Reasoning)</strong> for{" "}
        <strong>Human Being Audio</strong>, an independent one-person studio run
        by sole developer <strong>Sean Dearnaley</strong>, who originated the
        concept, set the musical brief, audited every milestone by ear, and
        directed every engineering pivot. Every metric, failure mode, and
        listening stem below is presented unvarnished so you can judge the work
        directly by ear and by evidence.
      </p>
    </div>

    <div className="codex-hero__grid">
      <div>
        <p className="codex-rubric">
          FOLIO I · HUMAN BEING AUDIO TECHNICAL MONOGRAPH · DECEMBER 2026
        </p>
        <h1 className="codex-title">
          Breakbone: Event-Conditioned Exact-Null 8-Stem Neural Drum Break
          Decompilation
        </h1>
        <p className="codex-subtitle">
          Decompiling a fused stereo drum break back into eight phase-coherent
          stems — Kick, Main Snare, Ghost Snare, Hats, Ride/Crash, Toms,
          Clap/Perc, and Room — paired with 9-class sub-millisecond MIDI, a
          mathematical unity sum, and a 23.83 MB dependency-free C++20 engine
          running up to 7.4× faster than real time on CPU.
        </p>

        <div className="codex-authors">
          <div className="codex-author codex-author--sole">
            <strong>Sean Dearnaley</strong>
            <span className="codex-author__role">
              · Sole Developer &amp; Founder, Human Being Audio · Concept,
              Musical Brief, Ear QA &amp; Product Direction
            </span>
          </div>
          <div className="codex-author">
            <strong>Gemini Neon (Extra High Reasoning)</strong>
            <span className="codex-author__role">
              · AI Research Model · Experiments, Architecture, Training, C++20
              Engineering &amp; Manuscript Text
            </span>
          </div>
        </div>

        <nav aria-label="Manuscript actions" className="codex-actions">
          <a className="codex-pill codex-pill--primary" href="#listening-bench">
            Listen to Stems
          </a>
          <a
            className="codex-pill"
            href={PAPER_LINKS.browserDemo}
            rel="noopener noreferrer"
            target="_blank"
          >
            Try in Browser ↗
          </a>
          <a
            className="codex-pill"
            href={PAPER_LINKS.cliRepo}
            rel="noopener noreferrer"
            target="_blank"
          >
            breakbone-cli ↗
          </a>
          <a
            className="codex-pill"
            href={PAPER_LINKS.hfWeights}
            rel="noopener noreferrer"
            target="_blank"
          >
            Weights (HF) ↗
          </a>
          <a className="codex-pill" href="#method">
            Architecture
          </a>
          <a className="codex-pill" href="#results">
            Benchmarks
          </a>
          <a className="codex-pill" href="#citation">
            BibTeX
          </a>
        </nav>
      </div>

      <CodexCrest />
    </div>

    <div className="codex-kpis">
      <div className="codex-kpi">
        <div className="codex-kpi__val">−138.7 dB</div>
        <div className="codex-kpi__label">Exact Unity Null</div>
        <div className="codex-kpi__note">
          Measured C++20 sum error across 8 stems vs. untouched input break
        </div>
      </div>
      <div className="codex-kpi">
        <div className="codex-kpi__val">+8.81 dB</div>
        <div className="codex-kpi__label">Zero-Oracle R3 Studio</div>
        <div className="codex-kpi__note">
          +5.70 dB across all 8 native stems (R6); −47.9 dB silent-stem floor
        </div>
      </div>
      <div className="codex-kpi">
        <div className="codex-kpi__val">7.4× RT</div>
        <div className="codex-kpi__label">Pure C++20 CPU Runtime</div>
        <div className="codex-kpi__note">
          7.46 s / 55 s full track (1.16 s / 4 s break) on M4 CPU · 151.7 ms MPS
        </div>
      </div>
      <div className="codex-kpi">
        <div className="codex-kpi__val">23.83 MB</div>
        <div className="codex-kpi__label">BBM2 Hybrid Quantized</div>
        <div className="codex-kpi__note">
          +0.003 dB drift vs. fp16 · 20.47 Colab units trained (22.32 total; $0)
        </div>
      </div>
    </div>
  </header>
);

const AbstractSection = () => (
  <section aria-labelledby="abstract-title" className="codex-section">
    <div className="codex-section__head">
      <span className="codex-section__num">§ 00</span>
      <h2 className="codex-section__title" id="abstract-title">
        Abstract
      </h2>
    </div>
    <div className="codex-folio-grid">
      <div className="codex-prose">
        <p className="codex-dropcap">
          Electronic producers working in drum &amp; bass, neurofunk, jungle,
          and breakbeat music spend hours slicing classic and custom stereo drum
          breaks — yet conventional stem splitters treat &ldquo;drums&rdquo; as
          a single monolithic output. Once a kick, accented backbeat snare,
          sixteenth-note ghost shuffle, hi-hat, ride cymbal, tom fill, handclap,
          and room tail are summed through tape or bus saturation, retuning a
          snare or swapping a kick without mangling overlapping cymbals becomes
          impossible with EQ or transient shapers alone.
        </p>
        <p>
          We present <strong>Breakbone</strong>, a two-stage event-conditioned
          8-stem neural drum decompiler built entirely on audited public-domain
          (CC0), permissive attribution (CC BY 4.0), and studio-owned drum
          sounds across <strong>313 strictly kit-disjoint training kits</strong>
          . Stage 1 (<strong>Breakbone-Transcribe</strong>, 10.21M parameters)
          uses a zero-downsampling 6-layer Macaron Conformer at 375 fps (2.67 ms
          hop) to detect nine primary percussive classes — explicitly
          distinguishing <em>Main Snare</em> from <em>Ghost Snare</em>, plus
          dedicated <em>Clap / Rim</em>, <em>Tom</em>, and <em>Aux Perc</em> —
          reaching 0.9418 global F1 @ 20 ms on held-out real human recordings
          (Main Snare 0.996, Tom 0.954). Stage 2 (
          <strong>Breakbone-Refine</strong>, 9.56M parameters) rasterizes those
          predicted hits into a 27-channel multi-scale event roll that modulates
          a clean-room{" "}
          <strong>
            8-Stem U-Net Bottleneck De-Mix Band-Split RoFormer with
            Frequency-Indexed Stereo RoPE (FIS-RoPE)
          </strong>{" "}
          and an optional <code>8×128</code> Global Kit Fingerprint FiLM across
          shared Per-Band FiLM and bottleneck Stem-Specific FiLM stages. A
          differentiable softmax mixture-consistency projection guarantees
          mathematically exact phase-coherent unity sum (
          <code>∑ S̃_k ≡ Z_mix</code>, measured at −125 to −138.7 dB null).
        </p>
        <p>
          In an equal-budget controlled architecture gate, the 9.53M De-Mix
          architecture swept an 18% larger independent RoFormer control (11.57M)
          6-for-6 across every held-out suite (+1.16 to +1.81 dB) while cutting
          silent-stem leak by −12.5 dB. Converged on the full 313-kit corpus,
          Breakbone achieves <strong>+8.81 dB</strong> zero-oracle SI-SDR on R3
          10-kit studio rooms, <strong>+6.75 dB</strong> on 174 BPM
          neuro-slammed breaks, <strong>+6.38 dB</strong> on 60s/70s vintage
          tape breaks, and <strong>+5.70 dB</strong> across all 8 native stems
          (with −47.9 dB silent-stem rejection). Packaged in a custom 23.83 MB
          int8/fp16 <code>BBM2</code> archive and executed by a zero-ML-runtime
          C++20 engine powering both <code>breakbone-cli</code> and a 9-bus
          AU/VST3/CLAP DAW plugin, Breakbone decompiles full 55-second stereo
          drum tracks in 7.46 s (7.4× real time) on CPU with 94.9–111.3 dB
          PyTorch bit-parity.
        </p>
      </div>
      <aside aria-label="Abstract marginalia" className="codex-margin">
        <div className="codex-gloss">
          <span className="codex-gloss__tag">GLOSS · WHY EXACT UNITY NULL</span>
          In a DAW, inserting a drum decompiler at default faders must sound
          bit-transparent against the dry break. Exact complex residual
          projection across all 8 stems means producers can retune only the main
          snare or solo a tom fill without introducing phasy comb-filtering on
          untouched channels.
        </div>
        <div className="codex-gloss codex-gloss--lapis">
          <span className="codex-gloss__tag">GLOSS · ZERO COMMERCIAL DATA</span>
          Zero commercial sample packs or copyrighted vintage breaks were
          ingested into training. Every listening clip on this page is rendered
          by the shipping C++20 engine from strictly unseen CC0 kits never heard
          during training.
        </div>
      </aside>
    </div>
  </section>
);

const BriefSection = () => (
  <section aria-labelledby="brief-title" className="codex-section" id="brief">
    <div className="codex-section__head">
      <span className="codex-section__num">§ 01</span>
      <h2 className="codex-section__title" id="brief-title">
        The Brief — In the Founder&apos;s Voice
      </h2>
    </div>
    <div className="codex-folio-grid">
      <blockquote className="codex-voice">
        <div className="codex-prose">
          <p>
            After building thirty plugins across Human Being Audio&apos;s suite,
            I wanted to stop adding combinations of familiar oscillators and
            filters and aim at something that genuinely breaks new ground — a
            tool that solves an everyday, unsolved headache for drum &amp; bass,
            neurofunk, jungle, and electronic producers.
          </p>
          <p>
            When you work with real drum breaks, the magic lives in the fused
            groove: the way a quiet ghost snare rubs against a ride cymbal
            inside a tape-saturated room. Yet the moment you want to pitch the
            main backbeat into the key of your bassline, pull the ghost shuffle
            forward, pull a tom fill out of a cymbal crash, replace a weak
            vintage kick with a modern sub-hit, or route each drum to its own
            mix bus and external reverb send in Ableton, you hit a wall.
            Existing stem splitters stop at &ldquo;drums&rdquo; as one lump, and
            EQing a fused break always carves holes out of everything sitting on
            top of it.
          </p>
          <p>
            I asked for Breakbone with three non-negotiable standards. First,{" "}
            <strong>no compromised audio quality</strong>: if the separation
            sounds smeared or leaves metallic phase artifacts, we don&apos;t
            ship it — prove the concept step by step, fix the underlying
            physics, and beat our own baselines cleanly rather than papering
            over flaws. Second,{" "}
            <strong>clean, trustworthy licensing and provenance</strong>: train
            on legally clean CC0 and open drum corpora we can stand behind, keep
            the weights compact, and make 9-bus multi-output DAW routing and a
            fast zero-dependency CLI first-class citizens. Third,{" "}
            <strong>disciplined compute</strong>: prove every architectural leap
            with controlled local ablations before spending GPU quota, so every
            parameter earns its keep in real tracks.
          </p>
        </div>
        <footer className="codex-voice__sig">
          — Sean Dearnaley · Sole Developer &amp; Founder, Human Being Audio
          (editorialized brief reflecting the project&apos;s founding
          requirements)
        </footer>
      </blockquote>
      <aside aria-label="Brief marginalia" className="codex-margin">
        <div className="codex-gloss codex-gloss--rubric">
          <span className="codex-gloss__tag">RULE ZERO · ORIGINALITY</span>
          Human Being Audio&apos;s internal Rule Zero asks whether an idea gives
          producers something no preset or existing product chain can deliver.
          Breakbone passed because native 8-stem drum decompilation with
          main-vs.-ghost snare isolation, exact unity null, and interactive MIDI
          correction did not exist in a local DAW tool.
        </div>
      </aside>
    </div>
  </section>
);

const ChronicleSection = () => (
  <section
    aria-labelledby="chronicle-title"
    className="codex-section"
    id="chronicle"
  >
    <div className="codex-section__head">
      <span className="codex-section__num">§ 02</span>
      <h2 className="codex-section__title" id="chronicle-title">
        Research Chronicle — Six Proof Gates from IS-NMFD to 8-Stem De-Mix
      </h2>
    </div>
    <p className="codex-prose" style={{ marginBlockEnd: "1.5rem" }}>
      Breakbone did not emerge from a single monolithic training run. It evolved
      through six explicit proof gates — an iterative back-and-forth between
      human musical judgement and AI-executed experiments — where negative
      results, physics audits, and equal-budget head-to-head gates shaped every
      architectural decision in the shipping engine.
    </p>
    <ol className="codex-chronicle">
      {CHRONICLE_STAGES.map((stage) => (
        <li className="codex-chronicle__item" key={stage.folio}>
          <div aria-hidden="true" className="codex-chronicle__folio">
            {stage.folio}
          </div>
          <div>
            <div className="codex-chronicle__top">
              <h3>{stage.title}</h3>
              <span className="codex-chronicle__badge">
                {stage.metricBadge}
              </span>
            </div>
            <dl className="codex-chronicle__grid">
              <div>
                <dt>CATALYST &amp; DIRECTION</dt>
                <dd>{stage.catalyst}</dd>
              </div>
              <div>
                <dt>EXPERIMENT EXECUTED</dt>
                <dd>{stage.experiment}</dd>
              </div>
              <div>
                <dt>MEASURED OUTCOME</dt>
                <dd>{stage.finding}</dd>
              </div>
            </dl>
          </div>
        </li>
      ))}
    </ol>
  </section>
);

const DataSection = () => (
  <section aria-labelledby="data-title" className="codex-section" id="data">
    <div className="codex-section__head">
      <span className="codex-section__num">§ 03</span>
      <h2 className="codex-section__title" id="data-title">
        Data Curation, Multi-Mic Room Physics &amp; Conditioning Perturbation
      </h2>
    </div>
    <div className="codex-folio-grid">
      <div className="codex-prose">
        <h3>1. Audited Open-License Corpus &amp; Strict Kit Isolation</h3>
        <p>
          To guarantee commercial safety and honest out-of-domain measurement,
          we scanned and audited publicly available <strong>CC0 1.0</strong>{" "}
          (public-domain), <strong>CC BY 4.0</strong>, and HBA-owned acoustic
          drum recordings, electronic and synthesized drum kits, live studio
          kits recorded with 13 to 16 microphone channels, and real human
          expressive drum performances from the drummer-indexed{" "}
          <em>Groove MIDI Dataset</em>. Commercial sample libraries and classic
          copyrighted breaks were strictly firewalled out of all training
          manifests. Every source is credited in{" "}
          <a
            href={PAPER_LINKS.credits}
            rel="noopener noreferrer"
            target="_blank"
          >
            CREDITS.md
          </a>
          .
        </p>
        <p>
          The shipping training pool spans{" "}
          <strong>313 strictly kit-disjoint kits</strong>, acoustic, electronic
          and synthesized, comprising <strong>4,923 individual hits</strong>{" "}
          (including{" "}
          <strong>1,016 DrumGizmo hits with real multi-mic rooms</strong> paired
          directly with their close mics), driven by real human groove timelines
          alongside dynamically synthesized 160–180 BPM jungle and neurofunk
          rolls, flams, tom turnarounds, handclaps, and ghost shuffles. Zero
          training kits overlap with the{" "}
          <strong>37 strictly held-out evaluation kits</strong> (13 CC0 kits and
          24 rendered from HBA&apos;s own synths, plus a local-only 10-kit
          studio evaluation suite reserved solely for offline R3/R5/R6
          measurement and strictly excluded from both training and the published
          listening examples on this page), covering six evaluation suites:{" "}
          <code>R1</code> (Unseen Clean), <code>R2</code> (174 BPM
          Neuro-Slammed), <code>R3</code> (Zero-Shot 10-Kit Studio),{" "}
          <code>R4</code> (60s/70s Vintage Tape), <code>R5</code> (32 s
          Multi-Section Long-Form), and <code>R6</code> (Native 8-Stem Studio +
          Vintage).
        </p>

        <h3>2. Causal 0–4 ms Room Physics &amp; Real Multi-Mic Rooms</h3>
        <p>
          Early diagnostic audits exposed a subtle physics flaw in synthetic
          reverb generation: exponentially decaying noise RIRs include energy at{" "}
          <code>t = 0 ms</code>, leaking dry transient clicks into the Room
          target stem. In real recording rooms, diffuse reflections arrive only
          after acoustic path delay. Breakbone combines real multi-mic room
          stems (sampled directly when available) with{" "}
          <code>make_diffuse_rir</code>:
        </p>
        <ul>
          <li>
            <strong>Causal pre-delay:</strong> samples from 0 to 4 ms are
            strictly zeroed so direct dry transients never contaminate the Room
            ground truth.
          </li>
          <li>
            <strong>Smooth onset envelope:</strong> a 4–10 ms half-Hann ramp
            builds early reflection density smoothly before frequency-dependent
            RT60 decay (0.20–1.05 s low, faster HF damping).
          </li>
          <li>
            <strong>Sub-bass clearance:</strong> a 75 Hz 2nd-order Butterworth
            high-pass filter removes artificial sub-rumble from diffuse room
            tails, keeping sub-fundamentals anchored strictly in the Kick stem.
          </li>
        </ul>

        <h3>3. Nonlinear Bus Residual Attribution &amp; Error Immunity</h3>
        <p>
          Real drum breaks are heavily compressed, tape-saturated, and sometimes
          12-bit crushed. Passing a sum of dry stems through a nonlinear master
          chain breaks linear additivity (<code>f(∑ s_k) ≠ ∑ f(s_k)</code>).
          Breakbone&apos;s synthesizer computes the instantaneous nonlinear bus
          residual <code>r(t) = x_mix(t) − ∑ s_k(t)</code> and attributes it
          back to each of the 8 stems proportionally to its 5 ms RMS envelope
          energy (<code>w_k(t) = E_k(t) / ∑ E_j(t)</code>). Every training
          target therefore sums <em>identically</em> to the nonlinearly
          processed mix even under hard bus clipping and 12-bit sampling.
        </p>
        <p>
          To keep Stage 2 immune to imperfect real-world transcriptions and
          sparse track breakdowns, training applies aggressive{" "}
          <strong>conditioning perturbation</strong> — 38% full-clip
          conditioning dropout, 20% whole-class dropout, 4–11% per-event
          dropout, ~6% Poisson phantom hit injections, realistic cross-class
          confusion swaps (main ↔ ghost snare ↔ clap/rim, hats ↔ ride ↔ aux
          perc, kick ↔ tom, plus 10% clip-wide hat ↔ ride swap), and ±1.5 ms
          timing jitter — plus <strong>18% sparse breakdown slices</strong> with
          3–5 muted stems so long-form arrangements stay clean when drums drop
          out.
        </p>
      </div>
      <aside aria-label="Data physics marginalia" className="codex-margin">
        <div className="codex-gloss">
          <span className="codex-gloss__tag">GLOSS · DYNAMIC VOLUME</span>
          Stage 1 saw 46,080 unique dynamically synthesized stereo breaks (36
          epochs); Stage 2 saw 61,440 unique 4-second stereo breaks (68.3 hours
          of continuous 48 kHz audio) generated on the fly across 313 kits so no
          exact break repeated twice.
        </div>
        <div className="codex-gloss codex-gloss--rubric">
          <span className="codex-gloss__tag">
            GLOSS · VINTAGE &amp; LONG-FORM
          </span>
          R4 and R6 Vintage model 1960s/70s breakbeat chains (30–75% stereo
          narrowing, tape saturation, console tilt, room bleed); R5 evaluates 32
          s full drum tracks spanning groove, stripped breakdown, fill, and
          drop.
        </div>
      </aside>
    </div>
  </section>
);

const MethodSection = () => (
  <section aria-labelledby="method-title" className="codex-section" id="method">
    <div className="codex-section__head">
      <span className="codex-section__num">§ 04</span>
      <h2 className="codex-section__title" id="method-title">
        Architecture &amp; Mathematical Formulation
      </h2>
    </div>

    <p className="codex-prose">
      Breakbone decouples <em>when each drum is struck</em> from{" "}
      <em>
        how complex stereo spectral energy is partitioned across all eight stems
      </em>
      . Inspired conceptually by cross-stem interaction in full-mix separation
      (Meta FAIR&apos;s{" "}
      <a
        href={PAPER_LINKS.deformerArxiv}
        rel="noopener noreferrer"
        target="_blank"
      >
        DeFormer
      </a>
      ), our Stage 2 trunk is an original clean-room{" "}
      <strong>U-Net Bottleneck De-Mix Band-Split RoFormer</strong> engineered
      specifically for event-conditioned drum acoustics with exact unity null
      and zero GPL code or weights. Step through the five stages below to
      inspect tensor dimensions and runtime budgets.
    </p>

    <ArchitectureStepper />

    <div
      className="codex-band-strip"
      aria-label="28-band acoustic drum partition"
    >
      {DRUM_BANDS.map((band) => (
        <div className="codex-band-cell" key={band.label}>
          <strong>{band.label}</strong>
          <span>
            {band.range} · {band.bins}
          </span>
        </div>
      ))}
    </div>

    <div className="codex-eq-grid">
      <div className="codex-eq">
        <div className="codex-eq__title">
          EQ. 1 · STAGE 1 9-CLASS TRANSCRIPTION OBJECTIVE
        </div>
        <div className="codex-eq__formula">
          L_trans = L_focal(p_10, y_10; γ=2, w_pos=2.6, w_cls, w_poly) +
          0.8·L_off(δ, δ*) + 0.8·L_vel(v, v*) + 0.35·L_mg(p_main, p_ghost)
        </div>
        <p className="codex-eq__note">
          Evaluated at 375 fps (hop = 128 samples = 2.67 ms at 48 kHz) across
          ten onset channels (nine primary drum classes plus auxiliary{" "}
          <code>any_snare</code>) with zero temporal downsampling, per-class
          balancing weights, and polyphony weighting. L1 sub-frame offset δ ∈
          [−0.5, +0.5] resolves timing below 0.5 ms, Smooth-L1 (β=0.05) fits
          strike velocity, and <code>L_mg = (p_main · p_ghost)</code> on snare
          frames suppresses simultaneous main/ghost double-triggers.
        </p>
      </div>

      <div className="codex-eq">
        <div className="codex-eq__title">
          EQ. 2 · 27-CH PER-BAND / STEM FiLM &amp; GLOBAL KIT FINGERPRINT FiLM
        </div>
        <div className="codex-eq__formula">
          h&apos;_(b,t) = (1 + γ_(b,t)) ⊙ h_(b,t) + β_(b,t), &nbsp; [γ, β] =
          E_band(b) ⊙ W_time(C_27(t))
          <br />
          g_k = Pool_t,b(H_bot, w_k) ∈ ℝ¹²⁸ &nbsp;→&nbsp; H&apos;_bot = (1 +
          tanh(γ_fp)) ⊙ H_bot + β_fp
        </div>
        <p className="codex-eq__note">
          Stage 1&apos;s nine event classes rasterize across three decay scales
          (impulse, 35 ms attack, 160 ms tail → 27 channels). Factorized
          Per-Band FiLM modulates all 28 subbands at shared encoder entry and
          exit, while Stem-Specific FiLM gates the 8 bottleneck streams at entry
          and midpoint. On long-form tracks, Pass 1 pools a hit-weighted 8×128
          Global Kit Fingerprint injected via zero-initialized residual FiLM so
          kit timbre stays locked across breakdowns and fills.
        </p>
      </div>

      <div className="codex-eq">
        <div className="codex-eq__title">
          EQ. 3 · U-NET DE-MIX, FIS-RoPE &amp; EXACT 8-STEM PROJECTION
        </div>
        <div className="codex-eq__formula">
          Attn_DeMix = Time(θ_T=10⁴) → Band(θ_F=256) → Stem(8×8, θ_S=32)
          <br />
          Ŝ_k = 2·tanh(0.5·M_k) ⊙ Z_mix + 0.15·R_k
          <br />
          S̃_k = Ŝ_k + softmax_k(W) ⊙ (Z_mix − ∑_j Ŝ_j) &nbsp;⇒&nbsp; ∑_k S̃_k ≡
          Z_mix
        </div>
        <p className="codex-eq__note">
          After a 4-layer shared full-resolution encoder (D=256, 28 bands, k=7
          attack conv), a 2× time- and 2× band-paired bottleneck (14
          macro-bands) expands into 8 explicit stem streams (D=128) where 2
          joint layers of Time, Macro-Band, and 8×8 Cross-Stem Self-Attention
          with Frequency-Indexed Stereo RoPE resolve overlapping transients
          before gated full-resolution U-Net skip fusion (D=64). Before COLA
          iSTFT, softmax residual projection enforces exact mixture conservation
          (−125 to −138.7 dB unity null).
        </p>
      </div>

      <div className="codex-eq">
        <div className="codex-eq__title">
          EQ. 4 · STAGE 2 MULTI-RESOLUTION &amp; SILENCE OBJECTIVE
        </div>
        <div className="codex-eq__formula">
          L_ref = 1.60·L_MR-STFT(N∈&#123;256,512,1024,2048&#125;) +
          0.65·L_wav-L1 + 0.06·L_SI-SDR + 2.50·L_sil
        </div>
        <p className="codex-eq__note">
          Combines stem-normalized complex + log-magnitude errors (0.65 complex
          + 0.35 log-mag) across four STFT scales (5.3 ms transient crack
          through 42.7 ms sub-kick fundamental), normalized active waveform L1,
          clamped active −SI-SDR with per-stem gradient weights, and a
          relative-RMS silent-stem leak penalty (−47.9 dB median silence floor
          on R6).
        </p>
      </div>
    </div>
  </section>
);

const ResultsSection = () => (
  <section
    aria-labelledby="results-title"
    className="codex-section"
    id="results"
  >
    <div className="codex-section__head">
      <span className="codex-section__num">§ 05</span>
      <h2 className="codex-section__title" id="results-title">
        Benchmarks, Controlled Architecture Gates &amp; Compute Audit
      </h2>
    </div>

    <div className="codex-folio-grid">
      <div className="codex-prose">
        <p>
          Every number below is measured on strictly kit-disjoint held-out audio
          using the exact same fixed-threshold decoding pipeline that ships in{" "}
          <code>breakbone-cli</code> and the Breakbone DAW plugin. Zero per-clip
          tuning or oracle MIDI assistance is used in any primary benchmark row.
        </p>
        <h3>
          Gate A — Negative Result: Why Global RoPE Attention Is Mandatory
        </h3>
        <p>
          An early controlled gate (<strong>B1 Gate</strong>) tested whether a
          2× time-strided Dilated-Conv U-Net (7.1M parameters) could replace
          dual-axis RoPE attention for faster CPU execution. The verdict was an
          unambiguous <strong>no</strong>: dropping global temporal attention
          collapsed Hats SI-SDR by −6.17 dB on R4 vintage (+4.99 → −1.18 dB) and
          dropped R4 average SI-SDR down to +2.94 dB. Cymbal decay tails and
          cross-bar kit consistency require global attention over the clip.
        </p>
        <h3>
          Gate B — Controlled 6-for-6 Sweep: 9.53M De-Mix vs. 11.57M Control
        </h3>
        <p>
          Before spending a single cloud GPU unit on full convergence, we ran a
          strictly controlled equal-budget head-to-head gate on local Apple M4
          Studio MPS (0.00 cloud units): an{" "}
          <strong>11.57M Scaled Independent RoFormer Control</strong> (D=192, 8
          layers, independent 8-stem output heads) versus our{" "}
          <strong>9.53M Clean-Room U-Net Bottleneck De-Mix + FIS-RoPE</strong>{" "}
          architecture — identical 313-kit corpus, identical Stage 1 roll,
          identical seed, identical 16-epoch budget. Despite having{" "}
          <strong>18% fewer parameters</strong>, De-Mix swept all six suites
          (R1–R6) by <strong>+1.16 to +1.81 dB</strong> and crushed silent-stem
          leak by <strong>−12.5 dB</strong> (−31.7 → −44.2 dB on R6). Scaling
          De-Mix + Global Kit Fingerprint to 40 epochs on Colab L4 (20.47 units)
          then drove zero-oracle R3 10-Kit Studio to <strong>+8.81 dB</strong>{" "}
          (+3.12 dB over the independent RoFormer baseline) and all 8 native
          stems positive on R6 (<strong>+5.70 dB</strong> Avg8, −47.9 dB silent
          floor).
        </p>
      </div>
      <aside aria-label="Benchmark marginalia" className="codex-margin">
        <div className="codex-gloss">
          <span className="codex-gloss__tag">GLOSS · C++20 VS PYTORCH CPU</span>
          Moving from PyTorch FP32 CPU (28.5 s / 4 s break) to our native C++20
          engine with Apple Accelerate BLAS, SIMD, and int8/fp16{" "}
          <code>BBM2</code> weights cut 4 s inference to{" "}
          <strong>1.16 s (3.5× RT)</strong> and full 55 s tracks to{" "}
          <strong>7.46 s (7.4× RT)</strong> — a 24.5× CPU speedup with
          94.9–111.3 dB bit-parity.
        </div>
        <div className="codex-gloss codex-gloss--lapis">
          <span className="codex-gloss__tag">GLOSS · COMPUTE DISCIPLINE</span>
          Both Stage 1 (9-class Conformer) and the entire head-to-head
          architecture gate ran locally on Apple M4 Studio MPS at{" "}
          <strong>0.00 cloud units</strong>. Final Stage 2 8-stem convergence
          consumed <strong>20.47 Colab Ultra units</strong> (22.32 total
          including aborted provisioning attempts) — costing $0 beyond the
          existing subscription.
        </div>
      </aside>
    </div>

    <TranscribeTable />
    <RefineTable />
    <Native8StemTable />
    <GateAblationBlock />
    <RuntimeAndComputeTables />
  </section>
);

const LimitationsSection = () => (
  <section
    aria-labelledby="limitations-title"
    className="codex-section"
    id="limitations"
  >
    <div className="codex-section__head">
      <span className="codex-section__num">§ 06</span>
      <h2 className="codex-section__title" id="limitations-title">
        Honest Limitations &amp; Open Research Frontiers
      </h2>
    </div>

    <div className="codex-folio-grid">
      <div className="codex-prose">
        <p>
          A useful scientific manuscript is clearest where its shipping model
          still reaches a ceiling. Breakbone has four real limitations you can
          verify directly in the tables and listening bench above:
        </p>
        <ol>
          <li>
            <strong>Sparse studio Clap / Rim recall:</strong> On dense studio
            kits (R6 Studio), dry rimshots and tight claps overlap spectrally
            with bright snare crack, yielding 0.498 Stage 1 F1 and +0.88 dB
            studio Clap/Perc SI-SDR (versus +3.65 dB on vintage breaks and +3.82
            dB on R5 Clip #9). In the Breakbone DAW plugin, clicking a
            misclassified event pill re-runs Stage 2 to reassign that transient
            cleanly, whereas zero-oracle CLI mode relies solely on Stage
            1&apos;s initial call.
          </li>
          <li>
            <strong>Quiet diffuse Room SI-SDR sensitivity:</strong> Even with
            causal 0–4 ms pre-delay and 1,016 DrumGizmo hits with real multi-mic
            rooms, diffuse room tails sit 18–25 dB below close mics.
            Phase-sensitive SI-SDR remains near 0 dB (+0.06 dB R6, +0.91 dB R3,
            −1.49 dB on 32 s R5) even when close stems isolate cleanly and the
            8-stem sum nulls to −138.7 dB.
          </li>
          <li>
            <strong>Offline vs. zero-latency live insert:</strong> Cross-stem
            8×8 attention across 14 paired macro-bands (28 fine drum bands) runs
            3.5× to 7.4× faster than real time on Apple M4 CPU (1.16 s per 4 s
            break; 7.46 s per 55 s track with <code>-j 8</code>) — fast for
            offline drag-and-drop DAW decompilation and stem routing, though not
            a zero-latency live bus insert.
          </li>
          <li>
            <strong>Scope boundary (drum tracks, not full mixes):</strong>{" "}
            Breakbone specializes strictly in drum breaks and isolated drum
            tracks; feeding a full electronic mix containing Reese basses,
            vocals, and morphing synth leads degrades transcription. Chaining a
            full-mix drum stem splitter upstream solves this cleanly without
            diluting Breakbone&apos;s drum specialization.
          </li>
        </ol>

        <h3>Open Research Frontiers</h3>
        <p>
          With 8-stem exact-null drum decompilation shipped in both{" "}
          <code>breakbone-cli</code> and the 9-bus DAW plugin, four open
          research threads motivate future Human Being Audio work:
        </p>
      </div>
      <aside aria-label="Limitations marginalia" className="codex-margin">
        <div className="codex-gloss codex-gloss--rubric">
          <span className="codex-gloss__tag">GLOSS · CLEAN-ROOM RULE</span>
          Every weight, tensor kernel, and training split in Breakbone is
          implemented clean-room in PyTorch and native C++20 on HBA&apos;s
          audited CC0/CC-BY datasets with zero GPL dependencies or borrowed
          checkpoints.
        </div>
      </aside>
    </div>

    <div className="codex-v3-grid">
      <article className="codex-v3-card">
        <div className="codex-v3-card__tag">
          FRONTIER I · ELECTRONIC FULL MIXES
        </div>
        <h3>Open-Vocabulary Synth &amp; Bass Separation</h3>
        <p>
          Full-mix splitters still struggle on neurofunk and techno where
          unlabeled patches morph wildly in timbre. Query-conditioned,
          exemplar-guided separation with dynamic patch tracking is the next
          unsolved problem beyond fixed stem taxonomies.
        </p>
      </article>

      <article className="codex-v3-card">
        <div className="codex-v3-card__tag">
          FRONTIER II · GPU PLUGIN BACKEND
        </div>
        <h3>Native Metal / CoreML Acceleration</h3>
        <p>
          Breakbone already runs at 151.7 ms per 4 s break (26.4× real time) on
          Apple Silicon MPS in PyTorch. Porting the BBM2 inference kernel to
          native Metal compute shaders will make interactive event-pill edits
          feel virtually instantaneous inside the DAW.
        </p>
      </article>

      <article className="codex-v3-card">
        <div className="codex-v3-card__tag">
          FRONTIER III · REAL STUDIO ROOMS
        </div>
        <h3>Expanded Multi-Mic Room Corpora</h3>
        <p>
          Scaling beyond 1,016 native multi-mic room hits with additional
          CC0/CC-BY close + overhead + stereo room recordings is the clearest
          path to lifting diffuse Room separation from +1 dB into +6–10 dB
          territory without losing close-mic clarity.
        </p>
      </article>

      <article className="codex-v3-card">
        <div className="codex-v3-card__tag">FRONTIER IV · GROOVE TRANSFER</div>
        <h3>Sub-Millisecond Micro-Timing Bridges</h3>
        <p>
          Stage 1&apos;s 375 fps sub-frame event roll captures human swing,
          drags, and ghost velocities to within 0.46 ms — enabling direct
          groove-extraction pipelines into Human Being Audio&apos;s synth and
          percussion engines.
        </p>
      </article>
    </div>
  </section>
);

const CitationSection = () => (
  <section
    aria-labelledby="citation-title"
    className="codex-section"
    id="citation"
  >
    <div className="codex-section__head">
      <span className="codex-section__num">§ 07</span>
      <h2 className="codex-section__title" id="citation-title">
        Reproducibility, Shipping Artifacts &amp; Citation
      </h2>
    </div>

    <div className="codex-prose" style={{ marginBlockEnd: "1.25rem" }}>
      <p>
        You can reproduce every C++20 benchmark and decompile your own drum
        breaks locally in under a minute using <code>breakbone-cli</code>{" "}
        (Apache-2.0 licensed) and the published <code>Breakbone-v3.bbm</code>{" "}
        model archive (verified SHA-256 checksum enforced automatically on
        download):
      </p>
    </div>

    <div className="codex-code-box">
      <div className="codex-code-box__head">
        <span>
          REPRODUCIBLE QUICKSTART · BREAKBONE-CLI (C++20 · ZERO ML RUNTIME)
        </span>
        <CopyButton label="Quickstart shell commands" text={QUICKSTART_CMD} />
      </div>
      <pre>{QUICKSTART_CMD}</pre>
    </div>

    <div className="codex-code-box">
      <div className="codex-code-box__head">
        <span>
          VERIFIED WEIGHT CHECKSUM · BREAKBONE-V3.BBM (23.83 MB · BBM2)
        </span>
        <CopyButton
          label="Breakbone-v3.bbm SHA-256"
          text={PAPER_LINKS.modelSha256}
        />
      </div>
      <pre>sha256: {PAPER_LINKS.modelSha256}</pre>
    </div>

    <div className="codex-code-box">
      <div className="codex-code-box__head">
        <span>BIBTEX CITATION</span>
        <CopyButton label="BibTeX citation" text={BIBTEX} />
      </div>
      <pre>{BIBTEX}</pre>
    </div>

    <footer className="codex-colophon-foot">
      <strong>
        COLOPHON · HUMAN BEING AUDIO (SOLE DEVELOPER: SEAN DEARNALEY)
      </strong>
      <br />
      Unlisted technical monograph reached directly from the Breakbone GitHub
      repositories (<code>breakbone-cli</code> and the companion DAW plugin).
      Produced for Human Being Audio&apos;s one-person studio —{" "}
      <strong>sole developer Sean Dearnaley</strong> (concept, musical brief,
      ear QA, and productization) — with research, training, C++20 inference
      engineering, and manuscript writing executed by{" "}
      <strong>Gemini Neon (Extra High Reasoning)</strong>. All embedded
      listening examples are 48 kHz lossless FLAC stems rendered by the shipping
      C++20 engine exclusively from held-out CC0 public-domain drum recordings.
    </footer>
  </section>
);

const BreakboneResearchPage = () => (
  <main className="codex" id="main">
    <div className="codex-ribbon">
      <div className="codex-ribbon__inner">
        <span className="codex-ribbon__sig">
          <span aria-hidden="true" className="codex-ribbon__dot" />
          BREAKBONE · SEAN DEARNALEY × GEMINI NEON
        </span>
        <nav aria-label="Manuscript sections" className="codex-ribbon__nav">
          <a href="#listening-bench">Listen</a>
          <a href="#brief">Brief</a>
          <a href="#chronicle">Chronicle</a>
          <a href="#data">Data &amp; Physics</a>
          <a href="#method">Method</a>
          <a href="#results">Benchmarks</a>
          <a href="#limitations">Limits</a>
          <a href="#citation">Cite</a>
        </nav>
      </div>
      <div aria-hidden="true" className="codex-progress" />
    </div>

    <article className="codex-wrap">
      <Frontispiece />
      <AbstractSection />

      <section
        aria-labelledby="bench-title"
        className="codex-section"
        id="listening-bench"
      >
        <div className="codex-section__head">
          <span className="codex-section__num">PLATE I</span>
          <h2 className="codex-section__title" id="bench-title">
            Interactive Listening Bench — Unseen CC0 8-Stem Breaks &amp; Edits
          </h2>
        </div>
        <p className="codex-prose" style={{ marginBlockEnd: "1.35rem" }}>
          Audition the shipping 8-stem separation directly in your browser. All
          four examples below use strictly held-out CC0 kits never heard during
          training, rendered by the native C++20 engine, decoded losslessly at
          48 kHz, and locked to a single Web Audio sample clock so switching
          between Original Mix, Ground-Truth Reference, Breakbone C++20 output,
          and musical transformations never shifts the playhead.
        </p>
        <ListeningBench />
        <div className="codex-video-placeholder">
          <span>
            <strong>PLATE I-B · DAW WALKTHROUGH VIDEO</strong> — 9-bus
            multi-output routing, live snare retuning, and interactive
            event-pill editing in Ableton Live.
          </span>
          <span>Scheduled for a future capture plate</span>
        </div>
      </section>

      <BriefSection />
      <ChronicleSection />
      <DataSection />
      <MethodSection />
      <ResultsSection />
      <LimitationsSection />
      <CitationSection />
    </article>
  </main>
);

export default BreakboneResearchPage;
