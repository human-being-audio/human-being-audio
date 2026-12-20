import {
  COMPUTE_LEDGER,
  GATE_ABLATION,
  NATIVE_8STEM_BENCHMARKS,
  REFINE_BENCHMARKS,
  RUNTIME_BENCHMARKS,
  TRANSCRIBE_BENCHMARKS,
} from "../../../lib/breakbone-paper.ts";

export const TranscribeTable = () => (
  <div className="codex-table-wrap">
    <div className="codex-table-title" id="table-1-title">
      Table 1 — Stage 1 Event Transcription (10.21M 6-Layer 9-Class Macaron
      Conformer): Drummer-Disjoint Real Human &amp; Zero-Shot Held-Out Suites
    </div>
    <div className="codex-table-scroll">
      <table aria-labelledby="table-1-title" className="codex-table">
        <thead>
          <tr>
            <th scope="col">Benchmark Suite</th>
            <th className="codex-cell--start" scope="col">
              Eval
            </th>
            <th scope="col">F1 @ 20 ms</th>
            <th scope="col">Med err (ms)</th>
            <th scope="col">Kick</th>
            <th scope="col">M-Snare</th>
            <th scope="col">G-Snare</th>
            <th scope="col">Clap/Rim</th>
            <th scope="col">C-Hat</th>
            <th scope="col">O-Hat</th>
            <th scope="col">Ride/Cr</th>
            <th scope="col">Tom</th>
            <th scope="col">Aux</th>
          </tr>
        </thead>
        <tbody>
          {TRANSCRIBE_BENCHMARKS.map((row) => (
            <tr
              data-highlight={row.highlight ? "true" : "false"}
              key={`${row.benchmark}-${row.scope}`}
            >
              <th scope="row">{row.benchmark}</th>
              <td className="codex-cell--start">{row.scope}</td>
              <td className="codex-num--gold">{row.f1At20ms}</td>
              <td>{row.medErrMs}</td>
              <td>{row.kick}</td>
              <td>{row.mainSnare}</td>
              <td>{row.ghostSnare}</td>
              <td>{row.clapRim}</td>
              <td>{row.closedHat}</td>
              <td>{row.openHat}</td>
              <td>{row.rideCrash}</td>
              <td>{row.tom}</td>
              <td>{row.auxPerc}</td>
            </tr>
          ))}
        </tbody>
      </table>
    </div>
    <p className="codex-table-note">
      Strict evaluation hygiene: zero kits overlap between train and held-out
      suites, and drummer IDs are strictly disjoint on real human Groove MIDI
      Dataset (GMD) audio. Rows marked <code>7-cls folded</code> merge Clap/Rim
      and Aux Perc into the Tom/Perc bin (<code>*</code>) for apples-to-apples
      comparison on 7-class ground truth. Every F1 is measured end-to-end with
      fixed thresholds and zero per-clip tuning.
    </p>
  </div>
);

export const RefineTable = () => (
  <div className="codex-table-wrap">
    <div className="codex-table-title" id="table-2-title">
      Table 2 — Stage 2 Zero-Oracle Separation Across R1–R4 (6-Stem Folded
      SI-SDR, dB): B1 Gate Conv-UNet vs. Independent RoFormer Baseline vs.
      Shipping 8-Stem De-Mix
    </div>
    <div className="codex-table-scroll">
      <table aria-labelledby="table-2-title" className="codex-table">
        <thead>
          <tr>
            <th scope="col">Benchmark (Zero-Oracle)</th>
            <th className="codex-cell--start" scope="col">
              Architecture
            </th>
            <th scope="col">Avg 6</th>
            <th scope="col">Kick</th>
            <th scope="col">M-Snare</th>
            <th scope="col">G-Snare</th>
            <th scope="col">Hats</th>
            <th scope="col">Ride/Tom</th>
            <th scope="col">Room</th>
            <th scope="col">Unity Null</th>
            <th scope="col">Silent Leak</th>
          </tr>
        </thead>
        <tbody>
          {REFINE_BENCHMARKS.map((row) => (
            <tr
              data-highlight={row.isShipping ? "true" : "false"}
              key={`${row.benchmark}-${row.model}`}
            >
              <th scope="row">{row.benchmark}</th>
              <td className="codex-cell--wrap">{row.model}</td>
              <td className="codex-num--gold">{row.avg6}</td>
              <td>{row.kick}</td>
              <td>{row.mainSnare}</td>
              <td>{row.ghostSnare}</td>
              <td>{row.hats}</td>
              <td>{row.rideTom}</td>
              <td>{row.room}</td>
              <td>{row.unityNull}</td>
              <td>{row.silentLeak}</td>
            </tr>
          ))}
        </tbody>
      </table>
    </div>
    <p className="codex-table-note">
      All metrics are strictly zero-oracle: Stage 2 receives only Stage 1&apos;s
      predicted event roll, never ground-truth MIDI. For 6-stem R1–R4 benchmarks
      Breakbone&apos;s native Ride/Crash, Toms, and Clap/Perc outputs are summed
      additively into the Ride/Tom bucket. Negative SI-SDR entries (such as
      sparse synthetic Room on R1) are reported verbatim without masking.
    </p>
  </div>
);

export const Native8StemTable = () => (
  <div className="codex-table-wrap">
    <div className="codex-table-title" id="table-3-title">
      Table 3 — Native 8-Stem Zero-Oracle Benchmarks (SI-SDR, dB): Unseen R6
      Studio + Vintage &amp; 32 s Multi-Section Long-Form Tracks (R5 with Pass-1
      Global Kit Fingerprint)
    </div>
    <div className="codex-table-scroll">
      <table aria-labelledby="table-3-title" className="codex-table">
        <thead>
          <tr>
            <th scope="col">Native 8-Stem Suite</th>
            <th scope="col">Avg 8</th>
            <th scope="col">Kick</th>
            <th scope="col">M-Snare</th>
            <th scope="col">G-Snare</th>
            <th scope="col">Hats</th>
            <th scope="col">Ride/Cr</th>
            <th scope="col">Toms</th>
            <th scope="col">Clap/P</th>
            <th scope="col">Room</th>
            <th scope="col">Unity Null</th>
            <th scope="col">Silent Leak</th>
          </tr>
        </thead>
        <tbody>
          {NATIVE_8STEM_BENCHMARKS.map((row) => (
            <tr
              data-highlight={row.highlight ? "true" : "false"}
              key={row.benchmark}
            >
              <th scope="row">{row.benchmark}</th>
              <td className="codex-num--gold">{row.avg8}</td>
              <td>{row.kick}</td>
              <td>{row.mainSnare}</td>
              <td>{row.ghostSnare}</td>
              <td>{row.hats}</td>
              <td>{row.rideCrash}</td>
              <td>{row.toms}</td>
              <td>{row.clapPerc}</td>
              <td>{row.room}</td>
              <td>{row.unityNull}</td>
              <td>{row.silentLeak}</td>
            </tr>
          ))}
        </tbody>
      </table>
    </div>
    <p className="codex-table-note">
      On R6 (36 unseen 8-stem clips combining studio and narrow-stereo vintage
      chains), all eight stems achieve positive zero-oracle SI-SDR with −47.9 dB
      median silent-stem rejection. On 32 s R5 tracks (groove → breakdown → fill
      → drop), Pass-1 Global Kit Fingerprint + overlap-add maintains +3.70 dB
      Avg8 (+1.79 dB during stripped breakdowns) and −125.9 dB unity null across
      section transitions.
    </p>
  </div>
);

export const GateAblationBlock = () => (
  <>
    <div className="codex-table-wrap">
      <div className="codex-table-title" id="table-4-title">
        Table 4 — Controlled Head-to-Head Architecture Gate (Equal 16-Epoch
        Local M4 MPS Budget, Identical Seed &amp; Corpus): Scaled Independent
        RoFormer (11.57M) vs. Clean-Room U-Net De-Mix + FIS-RoPE (9.53M)
      </div>
      <div className="codex-table-scroll">
        <table aria-labelledby="table-4-title" className="codex-table">
          <thead>
            <tr>
              <th scope="col">Held-Out Suite</th>
              <th scope="col">Control (11.57M)</th>
              <th scope="col">De-Mix (9.53M)</th>
              <th scope="col">Margin</th>
              <th className="codex-cell--start" scope="col">
                Diagnostic Observation
              </th>
            </tr>
          </thead>
          <tbody>
            {GATE_ABLATION.map((row) => (
              <tr
                data-highlight={row.deltaNumeric >= 1.45 ? "true" : "false"}
                key={row.benchmark}
              >
                <th scope="row">{row.benchmark}</th>
                <td>{row.controlScore}</td>
                <td className="codex-num--gold">{row.demixScore}</td>
                <td className="codex-num--gold">{row.deltaLabel}</td>
                <td className="codex-cell--wrap">{row.note}</td>
              </tr>
            ))}
          </tbody>
        </table>
      </div>
      <p className="codex-table-note">
        Both architectures trained on the exact same 313-kit corpus, Stage 1
        conditioning roll, batch stream, and 16-epoch local M4 Studio MPS budget
        (0.00 cloud units). Clean-Room U-Net Bottleneck De-Mix + FIS-RoPE won
        all 6 held-out benchmarks by +1.16 to +1.81 dB while using 18% fewer
        parameters and cutting R6 silent-stem leak by −12.5 dB (−31.7 → −44.2
        dB).
      </p>
    </div>

    <div
      aria-label="Visual comparison of De-Mix architecture margin over the 11.57M scaled RoFormer control across all six suites"
      className="codex-bars"
    >
      <div className="codex-eq__title">
        Controlled Gate Margin: 9.53M De-Mix + FIS-RoPE vs. 11.57M Independent
        RoFormer (Equal 16-Epoch Budget)
      </div>
      {GATE_ABLATION.map((row) => {
        const pct = Math.min(100, (row.deltaNumeric / 2) * 100);
        return (
          <div className="codex-bar-row" key={row.benchmark}>
            <span>{row.benchmark}</span>
            <div aria-hidden="true" className="codex-bar-row__track">
              <div
                className="codex-bar-row__fill"
                style={{ inlineSize: `${pct.toFixed(1)}%` }}
              />
            </div>
            <strong style={{ color: "var(--codex-gold)", textAlign: "end" }}>
              {row.deltaLabel}
            </strong>
          </div>
        );
      })}
    </div>
  </>
);

export const RuntimeAndComputeTables = () => (
  <>
    <div className="codex-table-wrap">
      <div className="codex-table-title" id="table-5-title">
        Table 5 — End-to-End Inference Speed &amp; BBM2 Hybrid Quantization (48
        kHz Stereo Audio on Apple M4 Studio)
      </div>
      <div className="codex-table-scroll">
        <table aria-labelledby="table-5-title" className="codex-table">
          <thead>
            <tr>
              <th scope="col">System</th>
              <th scope="col">Params</th>
              <th className="codex-cell--start" scope="col">
                Weight Footprint
              </th>
              <th className="codex-cell--start" scope="col">
                Apple MPS
              </th>
              <th className="codex-cell--start" scope="col">
                CPU Runtime
              </th>
              <th className="codex-cell--start" scope="col">
                Throughput &amp; Parity Audit
              </th>
            </tr>
          </thead>
          <tbody>
            {RUNTIME_BENCHMARKS.map((row) => (
              <tr
                data-highlight={row.isShipping ? "true" : "false"}
                key={row.system}
              >
                <th scope="row">{row.system}</th>
                <td>{row.params}</td>
                <td className="codex-cell--wrap">{row.footprint}</td>
                <td className="codex-cell--wrap">{row.mpsTime}</td>
                <td className="codex-num--gold codex-cell--wrap">
                  {row.cpuTime}
                </td>
                <td className="codex-cell--wrap">{row.notes}</td>
              </tr>
            ))}
          </tbody>
        </table>
      </div>
      <p className="codex-table-note">
        The shipping BBM2 archive (590 tensors) stores linear and Conv2d weights
        in per-channel int8 while preserving band-split projections, output mask
        heads, depthwise convolutions, and RMSNorm weights in fp16 — compacting
        the combined 19.77M two-stage architecture from 79.1 MB fp32 to 23.83 MB
        with +0.003 dB drift on R3 (−0.004 dB on R6) and 94.9–111.3 dB
        PyTorch↔C++20 bit-parity.
      </p>
    </div>

    <div className="codex-table-wrap">
      <div className="codex-table-title" id="table-6-title">
        Table 6 — Complete Shipping Model Training Compute Ledger
      </div>
      <div className="codex-table-scroll">
        <table aria-labelledby="table-6-title" className="codex-table">
          <thead>
            <tr>
              <th scope="col">Training Job</th>
              <th className="codex-cell--start" scope="col">
                Hardware
              </th>
              <th className="codex-cell--start" scope="col">
                Data Volume
              </th>
              <th scope="col">Colab Units</th>
              <th scope="col">Out-of-Pocket</th>
            </tr>
          </thead>
          <tbody>
            {COMPUTE_LEDGER.map((row) => (
              <tr
                data-highlight={row.job.startsWith("Total") ? "true" : "false"}
                key={row.job}
              >
                <th scope="row">{row.job}</th>
                <td className="codex-cell--wrap">{row.hardware}</td>
                <td className="codex-cell--wrap">{row.volume}</td>
                <td className="codex-num--gold">{row.units}</td>
                <td className="codex-num--gold">{row.cost}</td>
              </tr>
            ))}
          </tbody>
        </table>
      </div>
    </div>
  </>
);
