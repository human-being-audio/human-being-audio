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
  AblationBlock,
  RefineTable,
  RuntimeAndComputeTables,
  TranscribeTable,
} from "./tables.tsx";

import "./codex.css";

export const metadata: Metadata = {
  ...pageMeta("/research/breakbone", null),
  description:
    "AI-authored research manuscript on Breakbone v2: event-conditioned neural drum break decompilation with exact unity null and native C++20 inference.",
  robots: { index: false },
  title: "Breakbone · Research Manuscript",
};

const QUICKSTART_CMD = `# Clone and build zero-ML-runtime C++20 CLI
git clone ${PAPER_LINKS.cliRepo}.git
cd breakbone-cli
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel

# Fetch & SHA-256 verify 20.72 MB Breakbone-v2.bbm weights from Hugging Face
./build/breakbone --download

# Decompile any stereo drum break or full drum track into 6 stems + Groove.mid
./build/breakbone my-break.wav -o ./stems --verify-null`;

const DRUM_BANDS = [
  {
    bins: "2 bins / band (94 Hz)",
    label: "Sub & Kick Core",
    range: "0 – 1.13 kHz (12 bands)",
  },
  {
    bins: "4 bins / band (188 Hz)",
    label: "Snare Shell & Toms",
    range: "1.13 – 2.63 kHz (4 bands)",
  },
  {
    bins: "16 bins / band (750 Hz)",
    label: "Wire Snap & Stick Attack",
    range: "2.63 – 5.63 kHz (4 bands)",
  },
  {
    bins: "48–193 bins / band",
    label: "Hats, Ride Wash & Air",
    range: "5.63 – 24.0 kHz (4 bands)",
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
        synthetic room physics, neural training, controlled ablations, C++20
        inference engineering, and the writing of this manuscript — was
        conducted and authored by{" "}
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
          Breakbone: Event-Conditioned Exact-Null Neural Drum Break
          Decompilation
        </h1>
        <p className="codex-subtitle">
          Decompiling a fused stereo drum break back into six phase-coherent
          stems — explicitly separating primary backbeats from ghost-snare
          shuffles — paired with sub-millisecond MIDI, a mathematical unity sum,
          and a 20.72 MB dependency-free C++20 engine running 15.4× faster than
          real time on CPU.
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
        <div className="codex-kpi__val">−138.4 dB</div>
        <div className="codex-kpi__label">Exact Unity Null</div>
        <div className="codex-kpi__note">
          Measured C++20 sum error across 6 stems vs. untouched input break
        </div>
      </div>
      <div className="codex-kpi">
        <div className="codex-kpi__val">+5.91 dB</div>
        <div className="codex-kpi__label">Zero-Oracle R4 Vintage</div>
        <div className="codex-kpi__note">
          +10.44 dB over blind separation; only 0.21 dB below perfect-MIDI
          oracle
        </div>
      </div>
      <div className="codex-kpi">
        <div className="codex-kpi__val">15.4× RT</div>
        <div className="codex-kpi__label">Pure C++20 CPU Runtime</div>
        <div className="codex-kpi__note">
          0.26 s / 4 s break on M4 Studio CPU · 76.6 ms on Apple MPS
        </div>
      </div>
      <div className="codex-kpi">
        <div className="codex-kpi__val">20.72 MB</div>
        <div className="codex-kpi__label">BBM1 Hybrid Quantized</div>
        <div className="codex-kpi__note">
          0.00 dB SI-SDR loss vs. fp32 · 20.36 Colab units trained ($0 spent)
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
          sixteenth-note ghost shuffle, hi-hat, ride cymbal, and room tail are
          summed through tape or bus saturation, retuning a snare or swapping a
          kick without mangling overlapping cymbals becomes impossible with EQ
          or transient shapers alone.
        </p>
        <p>
          We present <strong>Breakbone v2</strong>, a two-stage
          event-conditioned neural drum decompiler built entirely on audited
          public-domain (CC0) and permissive attribution (CC BY 4.0) acoustic
          recordings. Stage 1 (<strong>Breakbone-Transcribe v2</strong>, 8.69M
          parameters) uses a zero-downsampling Macaron Conformer at 375 fps
          (2.67 ms hop) to detect seven percussive classes — explicitly
          distinguishing <em>Main Snare</em> from <em>Ghost Snare</em> — with
          sub-millisecond timing accuracy (0.945 global F1 @ 20 ms on held-out
          real human recordings). Stage 2 (<strong>Breakbone-Refine v2</strong>,
          6.94M parameters) rasterizes those predicted hits into a 21-channel
          multi-scale event roll that modulates a full-resolution 24-band
          dual-axis Band-Split RoFormer via factorized Per-Band FiLM across
          three network depths. A differentiable softmax mixture-consistency
          projection guarantees mathematically exact phase-coherent unity sum (
          <code>∑ S̃_k ≡ Z_mix</code>, measured at −125 to −138.6 dB null).
        </p>
        <p>
          On strictly kit-disjoint held-out benchmarks spanning clean kits, 174
          BPM neuro-slammed breaks, 10-kit zero-shot studio rooms, and 60s/70s
          vintage tape breaks, conditioning on Stage 1&apos;s predicted event
          roll yields <strong>+8.57 to +10.44 dB</strong> SI-SDR over blind
          separation with the same weights, closing the gap to a perfect-MIDI
          oracle to <strong>0.21 dB</strong> on vintage breaks. Packaged in a
          custom 20.72 MB int8/fp16 <code>BBM1</code> format and executed by a
          zero-ML-runtime C++20 engine, Breakbone decompiles full 3-minute drum
          tracks in ~11.7 s on CPU with zero Python or runtime dependencies.
        </p>
      </div>
      <aside aria-label="Abstract marginalia" className="codex-margin">
        <div className="codex-gloss">
          <span className="codex-gloss__tag">GLOSS · WHY EXACT UNITY NULL</span>
          In a DAW, inserting a drum decompiler at default faders must sound
          bit-transparent against the dry break. Exact complex residual
          projection means producers can retune only the main snare or mute only
          the kick without introducing phasy comb-filtering on untouched stems.
        </div>
        <div className="codex-gloss codex-gloss--lapis">
          <span className="codex-gloss__tag">GLOSS · ZERO COMMERCIAL DATA</span>
          Zero commercial sample packs or copyrighted vintage breaks were
          ingested into training. Every benchmark clip on this page is rendered
          from strictly unseen CC0 kits never heard during training.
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
            forward, replace a weak vintage kick with a modern sub-hit, or route
            just the snare to an external reverb send in Ableton, you hit a
            wall. Existing stem splitters stop at &ldquo;drums&rdquo; as one
            lump, and EQing a fused break always carves holes out of everything
            sitting on top of it.
          </p>
          <p>
            I asked for Breakbone with three non-negotiable standards. First,{" "}
            <strong>no compromised audio quality</strong>: if the separation
            sounds smeared or leaves metallic phase artifacts, we don&apos;t
            ship it — prove the concept step by step, and fix the underlying
            physics rather than papering over flaws. Second,{" "}
            <strong>clean, trustworthy licensing and provenance</strong>: train
            on legally clean CC0 and open drum corpora we can stand behind, keep
            the weights compact, and make multi-output DAW routing and a clean
            CLI first-class citizens. Third,{" "}
            <strong>disciplined compute</strong>: prove each technical hurdle
            with lean experiments before scaling up GPU spend, and leave a clear
            path for a heavier v3 once v2 earns its keep in real tracks.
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
          Breakbone passed because main-vs.-ghost snare separation with exact
          unity null and interactive MIDI correction did not exist in a local
          DAW tool.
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
        Research Chronicle — Inception, Dead Ends &amp; The v2 Pivot
      </h2>
    </div>
    <p className="codex-prose" style={{ marginBlockEnd: "1.5rem" }}>
      Breakbone did not emerge from a single monolithic training run. It evolved
      through six explicit proof gates — an iterative back-and-forth between
      human musical judgement and AI-executed experiments — where negative
      results and diagnostic failures shaped every architectural decision.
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
        Data Curation, Acoustic Room Physics &amp; Conditioning Perturbation
      </h2>
    </div>
    <div className="codex-folio-grid">
      <div className="codex-prose">
        <h3>1. Audited Open-License Corpus &amp; Strict Kit Isolation</h3>
        <p>
          To ensure commercial safety and honest out-of-domain measurement, we
          scanned and audited publicly available <strong>CC0</strong>{" "}
          (public-domain) and <strong>CC BY 4.0</strong> multi-velocity acoustic
          drum recordings, vintage single-mic drum kits, and real human
          expressive drum performances (including the drummer-indexed{" "}
          <em>Groove MIDI Dataset</em>). Commercial sample libraries and classic
          copyrighted breaks were strictly firewalled out of all training
          manifests.
        </p>
        <p>
          Breakbone v2 expands the clean multi-velocity acoustic training pool
          from 16 kits (v1) to <strong>126 strictly kit-disjoint kits</strong>{" "}
          comprising 3,166 individual multi-mic hit recordings and 5,522
          normalized audio buffers (close mics, overheads, and room mics),
          paired with 1,680 real human groove timelines plus synthetic 160–180
          BPM jungle/neurofunk rolls, flams, and ghost shuffles. Zero kits are
          shared with the <strong>31 held-out evaluation kits</strong> spanning
          four evaluation suites: <code>R1</code> (Unseen Clean),{" "}
          <code>R2</code> (174 BPM Neuro-Slammed), <code>R3</code> (Zero-Shot
          10-Kit Studio Rooms), and <code>R4</code> (60s/70s Narrow-Stereo
          Vintage Tape).
        </p>

        <h3>2. Fixing the 0–4 ms Room Physics Blocker</h3>
        <p>
          Diagnostic inspection of v1 exposed a subtle physics flaw in synthetic
          reverb generation: standard exponentially decaying noise RIRs include
          energy at <code>t = 0 ms</code>, leaking dry transient clicks into the
          Room target stem. In real recording rooms, early diffuse reflections
          arrive only after acoustic path delay. For v2 we engineered{" "}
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
            high-pass filter removes artificial sub-rumble from the diffuse room
            tail, keeping sub-fundamentals anchored strictly in the Kick stem.
          </li>
        </ul>

        <h3>3. Nonlinear Bus Residual Attribution &amp; Error Immunity</h3>
        <p>
          Real drum breaks are heavily compressed, tape-saturated, and sometimes
          12-bit crushed. Passing a sum of dry stems through a nonlinear master
          chain breaks naive linear additivity (<code>f(∑ s_k) ≠ ∑ f(s_k)</code>
          ). Breakbone&apos;s synthesizer computes the instantaneous nonlinear
          bus residual <code>r(t) = x_mix(t) − ∑ s_k(t)</code> and attributes it
          back to each stem proportionally to its 5 ms RMS envelope energy (
          <code>w_k(t) = E_k(t) / ∑ E_j(t)</code>). Every training target
          therefore sums <em>identically</em> to the nonlinearly processed mix
          even under hard bus clipping and 12-bit sampling.
        </p>
        <p>
          Finally, to eliminate the 1.4–3.7 dB drop between perfect-MIDI oracle
          training and noisy Stage 1 predictions observed in v1, Stage 2 trains
          with aggressive <strong>conditioning perturbation</strong>: 30%
          per-event dropout, 15% whole-class dropout, 5% false-positive event
          injections, realistic cross-class confusion swaps (main ↔ ghost snare,
          hats ↔ ride/perc), and ±1.5 ms timing jitter.
        </p>
      </div>
      <aside aria-label="Data physics marginalia" className="codex-margin">
        <div className="codex-gloss">
          <span className="codex-gloss__tag">GLOSS · TRAINING VOLUME</span>
          Stage 1 v2 saw 84,480 unique dynamically synthesized stereo breaks (44
          epochs × 1,920); Stage 2 v2 saw 56,320 unique 4-second stereo breaks
          (62.6 hours of continuous 48 kHz audio), all generated on the fly so
          no exact break ever repeated twice.
        </div>
        <div className="codex-gloss codex-gloss--rubric">
          <span className="codex-gloss__tag">GLOSS · VINTAGE DOMAIN</span>
          R4 simulates 1960s/70s breakbeat signal chains: 30–75% stereo
          narrowing, gentle tape saturation, 3-band vintage console tilt, and
          vinyl-era room bleed — testing generalization far outside modern
          close-miked kits.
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
      <em>how complex stereo spectral energy is partitioned</em>. Step through
      the five architectural stages below to inspect tensor dimensions,
      receptive fields, and exact runtime budgets.
    </p>

    <ArchitectureStepper />

    <div
      className="codex-band-strip"
      aria-label="24-band acoustic drum partition"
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
          EQ. 1 · STAGE 1 TRANSCRIPTION OBJECTIVE
        </div>
        <div className="codex-eq__formula">
          L_trans = L_focal(p, y; α=0.25, γ=2) + 0.35·L_focal(p_snare, y_snare)
          + 2.0·L_off(δ, δ*) + 1.5·L_vel(v, v*)
        </div>
        <p className="codex-eq__note">
          Evaluated at 375 fps (hop = 128 samples = 2.67 ms at 48 kHz) with zero
          temporal downsampling. Sub-frame offset δ ∈ [−0.5, +0.5] resolves hit
          timing below 0.6 ms; an auxiliary <code>any_snare</code> head
          stabilizes boundary decisions between soft backbeats and loud ghost
          hits.
        </p>
      </div>

      <div className="codex-eq">
        <div className="codex-eq__title">
          EQ. 2 · FACTORIZED 3-DEPTH PER-BAND FiLM
        </div>
        <div className="codex-eq__formula">
          h&apos;_(b,t) = (1 + γ_(b,t)) ⊙ h_(b,t) + β_(b,t), &nbsp; [γ_(b,t),
          β_(b,t)] = E_band(b) ⊙ W_time(C_21(t))
        </div>
        <p className="codex-eq__note">
          The 21-channel multi-scale event roll (7 classes × impulse / 35 ms
          attack / 160 ms tail) is projected into shared temporal modulation
          vectors and gated by learned per-band spectral embeddings at layer 0
          (entry), layer 3 (mid-trunk), and layer 6 (pre-decoder) — keeping
          parameter count compact while giving every drum subband distinct event
          control.
        </p>
      </div>

      <div className="codex-eq">
        <div className="codex-eq__title">
          EQ. 3 · COMPLEX MASKING &amp; EXACT UNITY-NULL PROJECTION
        </div>
        <div className="codex-eq__formula">
          Ŝ_k = 2·tanh(M_k) ⊙ Z_mix + 0.25·R_k
          <br />
          S̃_k = Ŝ_k + softmax_k(W) ⊙ (Z_mix − ∑_j Ŝ_j) &nbsp;⇒&nbsp; ∑_k S̃_k ≡
          Z_mix
        </div>
        <p className="codex-eq__note">
          Every complex STFT bin (513 bins, hop = 256 = 5.33 ms, Hann COLA)
          satisfies exact conservation of mixture energy by construction before
          inverse STFT. With zero fader edits, summing all six output stems
          nulls against the untouched input mix to floating-point floor (−125 to
          −138.6 dB).
        </p>
      </div>

      <div className="codex-eq">
        <div className="codex-eq__title">
          EQ. 4 · STAGE 2 MULTI-RESOLUTION SEPARATION LOSS
        </div>
        <div className="codex-eq__formula">
          L_ref = L_MR-STFT(Ŝ, S; N∈&#123;256,512,1024,2048&#125;) +
          0.30·L_invRMS-SNR + 0.15·L_sil
        </div>
        <p className="codex-eq__note">
          Combines L1 complex + log-magnitude errors across four STFT scales
          (5.3 ms transient crack through 42.7 ms sub-kick pitch), an
          inverse-RMS-weighted waveform SNR term so quiet ghost snares and rooms
          receive gradient parity with loud kicks, and a silent-stem leak
          penalty (−39.7 dB silence floor on R4).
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
        Benchmarks, Negative Ablation &amp; Compute Audit
      </h2>
    </div>

    <div className="codex-folio-grid">
      <div className="codex-prose">
        <p>
          Every number below is measured on strictly kit-disjoint held-out audio
          using the exact same fixed-threshold decoding pipeline that ships in{" "}
          <code>breakbone-cli</code>. No per-clip optimization or oracle MIDI
          assistance is used in any primary benchmark row.
        </p>
        <h3>Why B1 Gate Was Essential (A Negative Result Worth Keeping)</h3>
        <p>
          Before committing to v2&apos;s full Stage 2 training run, we ran a
          deliberate controlled gate (<strong>Phase B1 Gate</strong>, 3.62 Colab
          units) testing whether a fast 2× time-strided Dilated-Conv U-Net (7.1M
          parameters) could replace dual-axis RoFormer attention to speed up CPU
          inference. The answer was an unambiguous <strong>no</strong>: despite
          hitting 1.85 s on CPU, removing global RoPE Time Attention collapsed
          Hats SI-SDR by −4.66 dB on R4 vintage and cut R4 average SI-SDR from
          +5.91 dB down to +2.94 dB. High-hat decay tails and cross-bar kit
          consistency genuinely require global temporal attention at full 5.33
          ms resolution.
        </p>
        <p>
          Guided directly by B1 Gate, we instead shrank the full-resolution
          Band-Split RoFormer cleanly from 11.1M (D=192, 7 layers) to{" "}
          <strong>6.94M (D=160, 6 layers, SwiGLU 1.5×)</strong> — gaining both
          higher accuracy (+1.53 dB on R4 vintage, +1.31 dB on R3 10-kit studio)
          and a 1.34× faster trunk, before eliminating Python overhead entirely
          with a native C++20 inference engine.
        </p>
      </div>
      <aside aria-label="Benchmark marginalia" className="codex-margin">
        <div className="codex-gloss">
          <span className="codex-gloss__tag">GLOSS · C++20 VS PYTORCH CPU</span>
          Moving from 4-thread PyTorch CPU (3.43 s / 4 s break) to our native
          C++20 engine with Apple Accelerate BLAS and int8/fp16 BBM1 weights
          dropped inference to <strong>0.26 s / 4 s break</strong> (15.4× real
          time) — a 13× CPU speedup with zero accuracy loss.
        </div>
        <div className="codex-gloss codex-gloss--lapis">
          <span className="codex-gloss__tag">GLOSS · COMPUTE DISCIPLINE</span>
          The entire Option B v2 program (B1 Gate + Stage 1 v2 + Stage 2 v2)
          consumed <strong>20.36 Colab Ultra units</strong> — leaving 1,048.66
          included units untouched and costing $0 beyond the existing
          subscription.
        </div>
      </aside>
    </div>

    <TranscribeTable />
    <RefineTable />
    <AblationBlock />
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
        Honest Limitations &amp; The Breakbone v3 Frontier
      </h2>
    </div>

    <div className="codex-folio-grid">
      <div className="codex-prose">
        <p>
          A useful scientific manuscript is clearest where its current model
          reaches its ceiling. Breakbone v2 has four real limitations you can
          hear directly in the listening bench above:
        </p>
        <ol>
          <li>
            <strong>Continuous mono vintage cymbals vs. crisp hats:</strong> On
            narrow-stereo 1960s/70s drum breaks where an acoustic ride wash
            overlaps closed hi-hats in the same 5–14 kHz band, Stage 1
            occasionally assigns continuous cymbal shimmer to{" "}
            <code>ride_perc</code> rather than <code>hats</code>. In the DAW
            plugin, flipping a single misclassified event pill re-runs Stage 2
            in ~76 ms to move that energy cleanly — whereas zero-oracle CLI mode
            relies solely on Stage 1&apos;s initial call.
          </li>
          <li>
            <strong>Quiet diffuse room SI-SDR sensitivity:</strong> On sparse
            dry studio clips (R1), diffuse room tails sit 18–25 dB below the
            close mics; small phase errors in very low-energy room decay yield
            negative SI-SDR numbers (−5.59 dB on R1) even when the isolated kick
            and snares audition cleanly and the 6-stem sum nulls to −137 dB.
          </li>
          <li>
            <strong>Single-scale corpus plateau:</strong> An attempted bulk
            ingestion of a 96.4 GB expanded electronic drum archive timed out
            during automated cloud download, and Stage 2 v2&apos;s validation
            loss plateaued around epoch 24 on 126 synthetic kits. Reaching +9 to
            +12 dB zero-oracle across every stem requires real studio multi-mic
            drum stem recordings alongside synthetic breaks.
          </li>
          <li>
            <strong>Scope boundary (drum tracks, not full mixes):</strong>{" "}
            Breakbone v2 is specialized for drum breaks and isolated drum
            tracks; feeding a full song containing basslines and vocals degrades
            transcription. Chaining a full-mix drum stem splitter upstream
            solves this cleanly without diluting v2&apos;s drum specialization.
          </li>
        </ol>

        <h3>Breakbone v3 Research Roadmap (Clean-Room De-Mix Architecture)</h3>
        <p>
          Looking ahead, recent full-mix music source separation work — notably
          Meta FAIR&apos;s{" "}
          <a
            href={PAPER_LINKS.deformerArxiv}
            rel="noopener noreferrer"
            target="_blank"
          >
            DeFormer
          </a>{" "}
          (December 2026,{" "}
          <a
            href={PAPER_LINKS.deformerRepo}
            rel="noopener noreferrer"
            target="_blank"
          >
            code ↗
          </a>
          ) — demonstrates that explicitly modeling stem-to-stem interaction
          with rotary frequency-interleaved attention yields dramatic gains over
          independent band-split trunks. Our clean-room <strong>v3 plan</strong>{" "}
          adapts four algorithmic principles specifically for drum decompilation
          while preserving Breakbone&apos;s event conditioning, exact unity
          null, and commercial license independence:
        </p>
      </div>
      <aside aria-label="Limitations marginalia" className="codex-margin">
        <div className="codex-gloss codex-gloss--rubric">
          <span className="codex-gloss__tag">GLOSS · CLEAN-ROOM RULE</span>
          Breakbone v3 will never copy GPL-licensed reference weights or code.
          Architectural ideas (cross-stem attention, frequency-interleaved RoPE,
          global kit tokens) are implemented clean-room in PyTorch and native
          C++20 on HBA&apos;s audited CC0/CC-BY datasets.
        </div>
      </aside>
    </div>

    <div className="codex-v3-grid">
      <article className="codex-v3-card">
        <div className="codex-v3-card__tag">
          V3 PILLAR I · EXPANDED TAXONOMY
        </div>
        <h3>8 Dedicated Stems</h3>
        <p>
          Splits v2&apos;s combined <code>ride_perc</code> stem into{" "}
          <strong>Toms</strong> (pitched shell resonance),{" "}
          <strong>Ride / Crash</strong> (long metallic wash), and{" "}
          <strong>Clap / Aux Perc</strong> (shakers, tambourines, cowbells) —
          eight phase-coherent stems summing identically to unity.
        </p>
      </article>

      <article className="codex-v3-card">
        <div className="codex-v3-card__tag">
          V3 PILLAR II · DE-MIX ATTENTION
        </div>
        <h3>Cross-Stem Attention &amp; FIS-RoPE</h3>
        <p>
          Replaces independent output heads with explicit 8-stem cross-attention
          blocks (so an energy claim by Kick directly suppresses Snare/Room
          bleed at that exact millisecond) paired with frequency-interleaved
          rotary positional encodings.
        </p>
      </article>

      <article className="codex-v3-card">
        <div className="codex-v3-card__tag">V3 PILLAR III · TIMBRE LOCK</div>
        <h3>Global Kit Fingerprint</h3>
        <p>
          A lightweight clip-level timbre encoder attends over the full break to
          lock onto that specific drummer&apos;s snare fundamental and cymbal
          voicing, preventing class-flip drift across long 3-minute drum tracks.
        </p>
      </article>

      <article className="codex-v3-card">
        <div className="codex-v3-card__tag">
          V3 PILLAR IV · REAL MULTI-MIC DATA
        </div>
        <h3>Multi-Mic Real Stem Corpora</h3>
        <p>
          Supplements synthetic CC0 kit combinations with real open-license
          multi-microphone drum recordings (close mics + stereo overheads + room
          mics) to push zero-oracle Room and Cymbal separation into +8–12 dB
          territory.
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
        (Apache-2.0 licensed) and the published <code>Breakbone-v2.bbm</code>{" "}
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
        <span>VERIFIED WEIGHT CHECKSUM · BREAKBONE-V2.BBM (20.72 MB)</span>
        <CopyButton
          label="Breakbone-v2.bbm SHA-256"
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
      repositories (<code>breakbone-cli</code> and <code>breakbone</code>).
      Produced for Human Being Audio&apos;s one-person studio —{" "}
      <strong>sole developer Sean Dearnaley</strong> (concept, musical brief,
      ear QA, and productization) — with research, training, C++20 inference
      engineering, and manuscript writing executed by{" "}
      <strong>Gemini Neon (Extra High Reasoning)</strong>. All embedded
      listening examples are 48 kHz lossless FLAC stems rendered exclusively
      from held-out CC0 public-domain drum recordings.
    </footer>
  </section>
);

const BreakboneResearchPage = () => (
  <main className="codex" id="main">
    <div className="codex-ribbon">
      <div className="codex-ribbon__inner">
        <span className="codex-ribbon__sig">
          <span aria-hidden="true" className="codex-ribbon__dot" />
          BREAKBONE v2 · SEAN DEARNALEY × GEMINI NEON
        </span>
        <nav aria-label="Manuscript sections" className="codex-ribbon__nav">
          <a href="#listening-bench">Listen</a>
          <a href="#brief">Brief</a>
          <a href="#chronicle">Chronicle</a>
          <a href="#data">Data &amp; Physics</a>
          <a href="#method">Method</a>
          <a href="#results">Benchmarks</a>
          <a href="#limitations">Limits &amp; v3</a>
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
            Interactive Listening Bench — Unseen CC0 Breaks &amp; Musical Edits
          </h2>
        </div>
        <p className="codex-prose" style={{ marginBlockEnd: "1.35rem" }}>
          Audition the real separation directly in your browser. All four
          examples below use strictly held-out CC0 kits never heard during
          training, decoded losslessly at 48 kHz and locked to a single Web
          Audio sample clock so switching between Original Mix, Ground-Truth
          Reference, Breakbone v2 C++20 output, and musical transformations
          never shifts the playhead.
        </p>
        <ListeningBench />
        <div className="codex-video-placeholder">
          <span>
            <strong>PLATE I-B · DAW WALKTHROUGH VIDEO</strong> — Multi-output
            routing, live snare retuning, and interactive event-pill editing in
            Ableton Live.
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
