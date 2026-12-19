import {
  COMPUTE_LEDGER,
  CONDITIONING_ABLATION,
  REFINE_BENCHMARKS,
  RUNTIME_BENCHMARKS,
  TRANSCRIBE_BENCHMARKS,
} from "../../../lib/breakbone-paper.ts";

export const TranscribeTable = () => (
  <div className="codex-table-wrap">
    <table className="codex-table">
      <caption>
        Table 1 — Stage 1 Event Transcription (Breakbone-Transcribe v2 vs. v1):
        Zero-Shot Kit-Disjoint &amp; Drummer-Disjoint Real Human Benchmarks
      </caption>
      <thead>
        <tr>
          <th scope="col">Benchmark Suite</th>
          <th scope="col">Model</th>
          <th scope="col">F1 @ 5 ms</th>
          <th scope="col">F1 @ 20 ms</th>
          <th scope="col">Med err (ms)</th>
          <th scope="col">Kick</th>
          <th scope="col">M-Snare</th>
          <th scope="col">G-Snare</th>
          <th scope="col">C-Hat</th>
          <th scope="col">O-Hat</th>
          <th scope="col">Ride/Cr</th>
          <th scope="col">Tom/P</th>
        </tr>
      </thead>
      <tbody>
        {TRANSCRIBE_BENCHMARKS.map((row) => (
          <tr
            data-highlight={row.isV2 ? "true" : "false"}
            key={`${row.benchmark}-${row.model}`}
          >
            <th scope="row">{row.benchmark}</th>
            <td>{row.model}</td>
            <td className="codex-num--gold">{row.f1At5ms}</td>
            <td className="codex-num--gold">{row.f1At20ms}</td>
            <td>{row.medErrMs}</td>
            <td>{row.kick}</td>
            <td>{row.mainSnare}</td>
            <td>{row.ghostSnare}</td>
            <td>{row.closedHat}</td>
            <td>{row.openHat}</td>
            <td>{row.rideCrash}</td>
            <td>{row.tomPerc}</td>
          </tr>
        ))}
      </tbody>
    </table>
    <p className="codex-table-note">
      Strict evaluation hygiene: zero kits overlap between train and R1–R4, and
      drummer IDs are strictly disjoint on real human Groove MIDI Dataset (GMD)
      splits. Every F1 figure is measured end-to-end with fixed decoding
      thresholds and no clip-specific tuning.
    </p>
  </div>
);

export const RefineTable = () => (
  <div className="codex-table-wrap">
    <table className="codex-table">
      <caption>
        Table 2 — Stage 2 Zero-Oracle 6-Stem SI-SDR (dB): v1 RoFormer vs. B1
        Gate Conv-UNet Ablation vs. v2 Compact RoFormer
      </caption>
      <thead>
        <tr>
          <th scope="col">Benchmark (Zero-Oracle)</th>
          <th scope="col">Architecture</th>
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
            data-highlight={row.isV2 ? "true" : "false"}
            key={`${row.benchmark}-${row.model}`}
          >
            <th scope="row">{row.benchmark}</th>
            <td>{row.model}</td>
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
    <p className="codex-table-note">
      All metrics are computed strictly zero-oracle: Stage 2 receives only Stage
      1&apos;s predicted event roll, never ground-truth MIDI. Negative SI-SDR
      entries (such as sparse Room on R1 or dense neuro Ride/Tom bleed on R2)
      are reported verbatim without masking or omission.
    </p>
  </div>
);

export const AblationBlock = () => (
  <>
    <div className="codex-table-wrap">
      <table className="codex-table">
        <caption>
          Table 3 — Event-Conditioning Ablation on Breakbone v2 (6.94M Compact
          RoFormer): Blind vs. Zero-Oracle vs. Perfect-MIDI Oracle
        </caption>
        <thead>
          <tr>
            <th scope="col">Held-Out Suite</th>
            <th scope="col">Blind (Zero Roll)</th>
            <th scope="col">Zero-Oracle (Stage 1)</th>
            <th scope="col">Oracle (True MIDI)</th>
            <th scope="col">Conditioning Gain</th>
            <th scope="col">Gap to Oracle</th>
          </tr>
        </thead>
        <tbody>
          {CONDITIONING_ABLATION.map((row) => (
            <tr
              data-highlight={row.benchmark.startsWith("R4") ? "true" : "false"}
              key={row.benchmark}
            >
              <th scope="row">{row.benchmark}</th>
              <td>{row.blind}</td>
              <td className="codex-num--gold">{row.zeroOracle}</td>
              <td>{row.oracle}</td>
              <td className="codex-num--gold">{row.condGain}</td>
              <td>{row.remainingGap}</td>
            </tr>
          ))}
        </tbody>
      </table>
      <p className="codex-table-note">
        Conditioning Gain = Zero-Oracle minus Blind SI-SDR (all evaluated on the
        exact same v2 checkpoint). Feeding Stage 1&apos;s sub-millisecond event
        roll lifts separation by +8.57 to +10.44 dB across every unseen domain
        and closes the oracle gap on 60s/70s vintage breaks to 0.21 dB.
      </p>
    </div>

    <div
      aria-label="Visual comparison of event-conditioning SI-SDR gain across held-out suites"
      className="codex-bars"
    >
      <div className="codex-eq__title">
        Event-Conditioning Lift Over Blind Separation (Zero-Oracle vs. Zero
        Roll, Same Weights)
      </div>
      {CONDITIONING_ABLATION.map((row) => {
        const pct = Math.min(100, (row.gainNumeric / 11.5) * 100);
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
              {row.condGain}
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
      <table className="codex-table">
        <caption>
          Table 4 — End-to-End Inference Speed &amp; BBM1 Hybrid Quantization
          (4.0 s Stereo 48 kHz Break on Apple M4 Studio)
        </caption>
        <thead>
          <tr>
            <th scope="col">System</th>
            <th scope="col">Params</th>
            <th scope="col">Weight Footprint</th>
            <th scope="col">Apple MPS</th>
            <th scope="col">CPU Runtime</th>
            <th scope="col">Speedup / Quantization Audit</th>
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
              <td>{row.footprint}</td>
              <td>{row.mpsTime}</td>
              <td className="codex-num--gold">{row.cpuTime}</td>
              <td>{row.speedup}</td>
            </tr>
          ))}
        </tbody>
      </table>
      <p className="codex-table-note">
        The shipping BBM1 archive stores linear and Conv2d weights in
        per-channel int8 while keeping band-split projections, output mask
        heads, depthwise convolutions, and layer norms in fp16 — shrinking the
        combined two-stage model from 62.6 MB fp32 to 20.72 MB with 0.00 dB
        measured SI-SDR degradation across R1–R4.
      </p>
    </div>

    <div className="codex-table-wrap">
      <table className="codex-table">
        <caption>
          Table 5 — Complete Breakbone v2 (Option B) Training Compute Ledger
        </caption>
        <thead>
          <tr>
            <th scope="col">Training Job</th>
            <th scope="col">Hardware</th>
            <th scope="col">Data Volume</th>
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
              <td>{row.hardware}</td>
              <td>{row.volume}</td>
              <td className="codex-num--gold">{row.units}</td>
              <td className="codex-num--gold">{row.cost}</td>
            </tr>
          ))}
        </tbody>
      </table>
    </div>
  </>
);
