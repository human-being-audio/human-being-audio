"use client";

import type { ChangeEvent } from "react";
import { useCallback, useEffect, useMemo, useRef, useState } from "react";

import {
  SAMPLE_RATE,
  evaluateMagnitudeDb,
  generateSyntheticImprintSource,
  resolveLattice,
  runBurgLpcImprint,
} from "../dsp-math.ts";
import type { CubeCorner, ImprintKind } from "../dsp-math.ts";
import { drawBodeCanvas, drawZPlaneCanvas } from "./field-guide-canvases.ts";
import { CPP_BURG, CodeExcerpt, PlayButton } from "./guide-primitives.tsx";
import {
  closeContextQuietly,
  getAudioContextConstructor,
} from "./use-pole-field-audio.ts";
import type { SharedLabProps } from "./use-pole-field-audio.ts";

const LAB5_Z_W = 300;
const LAB5_Z_H = 240;
const LAB5_BODE_W = 420;
const LAB5_BODE_H = 240;

type SelectedImprint = ImprintKind | "upload";

const IMPRINT_TARGETS: readonly (readonly [ImprintKind, string])[] = [
  ["vowel", "Ah vowel"],
  ["snare", "Metallic Snare"],
  ["brass", "Brass Growl"],
  ["bell", "Glass Bell"],
];

const FORMANT_LABELS = ["Peak 1", "Peak 2", "Peak 3", "Peak 4"] as const;

const createInitialCorner = (): CubeCorner => {
  const src = generateSyntheticImprintSource("vowel");
  return runBurgLpcImprint(src.samples, src.sampleRate);
};

const decodeAudioFile = async (
  file: File,
  AudioCtx: typeof AudioContext
): Promise<{ corner: CubeCorner; sampleRate: number }> => {
  const buf = await file.arrayBuffer();
  const ctx = new AudioCtx();
  try {
    const decoded = await ctx.decodeAudioData(buf);
    const ch0 = decoded.getChannelData(0);
    const corner = runBurgLpcImprint(ch0, decoded.sampleRate);
    return { corner, sampleRate: decoded.sampleRate };
  } finally {
    closeContextQuietly(ctx);
  }
};

const Lab5BurgImprint = ({
  activeAudioLab,
  toggleLabAudio,
  postAudioState,
}: SharedLabProps) => {
  const [imprintKind, setImprintKind] = useState<SelectedImprint>("vowel");
  const [imprintLabel, setImprintLabel] = useState(IMPRINT_TARGETS[0][1]);
  const [imprintCorner, setImprintCorner] =
    useState<CubeCorner>(createInitialCorner);
  const choiceRef = useRef(0);
  const lab5ZRef = useRef<HTMLCanvasElement | null>(null);
  const lab5BodeRef = useRef<HTMLCanvasElement | null>(null);

  const lab5Lattice = useMemo(
    () =>
      resolveLattice({
        cubeIndex: 0,
        resAmount: 0.52,
        activeStages: 7,
        topology: 0,
        customCorner: imprintCorner,
      }),
    [imprintCorner]
  );

  useEffect(() => {
    postAudioState("lab5", {
      mode: "lattice",
      source: "reese",
      topology: 0,
      activeStages: 7,
      drive: 0.28,
      drivePos: 1,
      subLock: true,
      makeup: lab5Lattice.makeupLinear,
      stages: lab5Lattice.stages,
    });
  }, [lab5Lattice, postAudioState]);

  useEffect(() => {
    drawZPlaneCanvas(
      lab5ZRef.current,
      LAB5_Z_W,
      LAB5_Z_H,
      lab5Lattice.stages,
      7
    );
    drawBodeCanvas(
      lab5BodeRef.current,
      LAB5_BODE_W,
      LAB5_BODE_H,
      (hz) => evaluateMagnitudeDb(lab5Lattice, 7, 0, hz, SAMPLE_RATE),
      "#66d9e8"
    );
  }, [lab5Lattice]);

  const handleSelectSyntheticImprint = useCallback(
    (kind: ImprintKind, label: string) => {
      choiceRef.current += 1;
      setImprintKind(kind);
      setImprintLabel(label);
      const src = generateSyntheticImprintSource(kind);
      setImprintCorner(runBurgLpcImprint(src.samples, src.sampleRate));
    },
    []
  );

  const decodeAndImprint = useCallback(async (file: File): Promise<void> => {
    choiceRef.current += 1;
    const choice = choiceRef.current;
    const AudioCtx = getAudioContextConstructor();
    if (AudioCtx === undefined) {
      setImprintLabel("Web Audio is unavailable in this browser.");
      return;
    }
    try {
      const { corner, sampleRate } = await decodeAudioFile(file, AudioCtx);
      if (choice !== choiceRef.current) {
        return;
      }
      setImprintKind("upload");
      setImprintLabel(`${file.name} (${sampleRate} Hz)`);
      setImprintCorner(corner);
    } catch {
      if (choice === choiceRef.current) {
        setImprintLabel("Could not decode this file. Try a WAV or MP3.");
      }
    }
  }, []);

  const handleAudioUpload = useCallback(
    (e: ChangeEvent<HTMLInputElement>) => {
      const file = e.target.files?.[0];
      e.target.value = "";
      if (file === undefined) {
        return;
      }
      void decodeAndImprint(file);
    },
    [decodeAndImprint]
  );

  return (
    <>
      <p className="pf-task">
        Play the imprint. Switch from Ah vowel to Glass Bell. Listen for the
        glassy ring over the same bass note. The filter borrows the bell’s
        resonant peaks.
      </p>
      <div className="fg-chips">
        <PlayButton
          id="lab5"
          sound="imprint"
          activeAudioLab={activeAudioLab}
          toggleLabAudio={toggleLabAudio}
        />
        <output className="pf-imprint">{imprintLabel}</output>
      </div>
      <div className="fg-bench__body fg-bench__body--wide">
        <div className="fg-bench__stage">
          <div className="fg-canvas-pair">
            <div className="fg-canvas-box">
              <span className="fg-canvas-label">Poles (×) and zeros (○)</span>
              <canvas
                ref={lab5ZRef}
                width={LAB5_Z_W}
                height={LAB5_Z_H}
                aria-label="Peaks and dips measured from the chosen sound"
              />
            </div>
            <div className="fg-canvas-box">
              <span className="fg-canvas-label">Filter response</span>
              <canvas
                ref={lab5BodeRef}
                width={LAB5_BODE_W}
                height={LAB5_BODE_H}
                aria-label="Frequency response of imprinted filter"
              />
            </div>
          </div>
        </div>

        <div className="fg-bench__controls">
          <fieldset>
            <legend>Modelled sounds</legend>
            <div className="fg-chips">
              {IMPRINT_TARGETS.map(([id, label]) => (
                <button
                  key={id}
                  type="button"
                  className="fg-chip"
                  aria-pressed={imprintKind === id}
                  onClick={() => {
                    handleSelectSyntheticImprint(id, label);
                  }}
                >
                  {label}
                </button>
              ))}
            </div>
          </fieldset>

          <label className="fg-dropzone">
            <span>Or choose a short recording. It stays in this browser.</span>
            <input type="file" accept="audio/*" onChange={handleAudioUpload} />
          </label>

          <div className="fg-readout">
            {FORMANT_LABELS.map((slotLabel, idx) => {
              const st = imprintCorner.stages[idx];
              return (
                <div key={slotLabel} className="fg-stat">
                  <span className="fg-stat__k">{slotLabel}</span>
                  <span className="fg-stat__v">
                    {Math.round(st.poleHz)} Hz · Q{st.poleQ.toFixed(1)}
                  </span>
                </div>
              );
            })}
          </div>
        </div>
      </div>
      <CodeExcerpt
        file="products/pole-field/core/src/imprint_lpc.cpp"
        lines="123-131"
        explanation="The plug-in measures how each sample relates to its neighbours. From those measurements it estimates which frequencies ring out and sets the filter peaks."
        prompt="Show the part of my sample used to find the peaks. Let me select the sustained note after the attack and compare the two results."
        code={CPP_BURG}
      />
    </>
  );
};

export default Lab5BurgImprint;
