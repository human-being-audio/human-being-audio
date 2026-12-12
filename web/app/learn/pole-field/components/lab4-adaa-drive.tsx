"use client";

import { useEffect, useMemo, useRef, useState } from "react";

import { evaluateAdaaSpectrum } from "../dsp-math.ts";
import type { AdaaOversampleRate, AdaaShaperKind } from "../dsp-math.ts";
import { drawLab4SpectrumCanvas } from "./field-guide-canvases.ts";
import {
  CPP_ADAA,
  Choices,
  CodeExcerpt,
  PlayButton,
  SliderControl,
} from "./guide-primitives.tsx";
import type { SharedLabProps } from "./use-pole-field-audio.ts";

const LAB4_SPEC_W = 640;
const LAB4_SPEC_H = 250;

const SHAPER_OPTIONS: readonly (readonly [AdaaShaperKind, string])[] = [
  ["buchla", "West Fold"],
  ["clip", "Hard Clip"],
  ["tanh", "Tanh Tube"],
];

const OS_OPTIONS: readonly (readonly [AdaaOversampleRate, string])[] = [
  [1, "1×"],
  [2, "2×"],
];

const Lab4AdaaDrive = ({
  activeAudioLab,
  toggleLabAudio,
  postAudioState,
}: SharedLabProps) => {
  const [adaaDrive, setAdaaDrive] = useState(5.5);
  const [adaaFreq, setAdaaFreq] = useState(2130);
  const [adaaShaper, setAdaaShaper] = useState<AdaaShaperKind>("buchla");
  const [adaaOs, setAdaaOs] = useState<AdaaOversampleRate>(1);
  const [adaaEnabled, setAdaaEnabled] = useState(true);
  const lab4SpecRef = useRef<HTMLCanvasElement | null>(null);

  const lab4Data = useMemo(
    () => evaluateAdaaSpectrum(adaaDrive, adaaFreq, adaaShaper, adaaOs),
    [adaaDrive, adaaFreq, adaaShaper, adaaOs]
  );

  useEffect(() => {
    postAudioState("lab4", {
      mode: "adaa",
      adaaEnabled,
      adaaDrive,
      adaaFreq,
      adaaShaper,
      adaaOs,
    });
  }, [adaaEnabled, adaaDrive, adaaFreq, adaaShaper, adaaOs, postAudioState]);

  useEffect(() => {
    drawLab4SpectrumCanvas(
      lab4SpecRef.current,
      LAB4_SPEC_W,
      LAB4_SPEC_H,
      lab4Data
    );
  }, [lab4Data]);

  return (
    <>
      <p className="pf-task">
        Start with the volume low. Play the tone and turn anti-aliasing off.
        Sweep the pitch up slowly. Listen for stray whistles that slide down.
        Switch it back on and repeat.
      </p>
      <div className="fg-chips">
        <PlayButton
          id="lab4"
          sound="tone"
          activeAudioLab={activeAudioLab}
          toggleLabAudio={toggleLabAudio}
        />
        <button
          type="button"
          className="fg-chip"
          aria-pressed={adaaEnabled}
          onClick={() => {
            setAdaaEnabled((v) => !v);
          }}
        >
          Anti-aliasing {adaaEnabled ? "on" : "off"}
        </button>
      </div>
      <div className="fg-bench__body fg-bench__body--wide">
        <div className="fg-bench__stage">
          <div className="fg-canvas-box">
            <span className="fg-canvas-label">Overtones · 0 to 24 kHz</span>
            <canvas
              ref={lab4SpecRef}
              width={LAB4_SPEC_W}
              height={LAB4_SPEC_H}
              aria-label="Unwanted tones in red compared with anti-aliasing in green"
            />
          </div>
          <p>
            The graph estimates the loudest stray tone in a 48 kHz session. Red
            shows raw distortion at 1×. Green includes anti-aliasing and the
            chosen oversampling.
          </p>
          <div className="fg-readout">
            <div className="fg-stat">
              <span className="fg-stat__k">Raw</span>
              <span
                className="fg-stat__v"
                style={{ color: "oklch(0.74 0.16 18)" }}
              >
                {lab4Data.naiveAliasDb.toFixed(1)} dB
              </span>
            </div>
            <div className="fg-stat">
              <span className="fg-stat__k">Treated</span>
              <span
                className="fg-stat__v"
                style={{ color: "oklch(0.78 0.15 156)" }}
              >
                {lab4Data.adaaAliasDb.toFixed(1)} dB
              </span>
            </div>
            <div className="fg-stat">
              <span className="fg-stat__k">Reduction</span>
              <span
                className="fg-stat__v"
                style={{ color: "oklch(0.80 0.14 202)" }}
              >
                {lab4Data.reductionDb.toFixed(1)} dB
              </span>
            </div>
          </div>
        </div>

        <div className="fg-bench__controls">
          <Choices
            label="Distortion"
            options={SHAPER_OPTIONS}
            value={adaaShaper}
            onChange={setAdaaShaper}
          />
          <Choices
            label="Oversampling"
            options={OS_OPTIONS}
            value={adaaOs}
            onChange={setAdaaOs}
          />
          <SliderControl
            id="l4-drive"
            label="Drive"
            min={1.2}
            max={10}
            step={0.1}
            value={adaaDrive}
            displayValue={`${adaaDrive.toFixed(1)}×`}
            onChange={setAdaaDrive}
          />
          <SliderControl
            id="l4-freq"
            label="Pitch"
            min={420}
            max={5400}
            step={10}
            value={adaaFreq}
            displayValue={`${adaaFreq} Hz`}
            onChange={setAdaaFreq}
          />
        </div>
      </div>
      <CodeExcerpt
        file="modules/dsp/include/hba/dsp/adaa.h"
        lines="464-471"
        explanation="Distortion can create overtones too high to reproduce. They fold back as new pitches. This part of the plug-in uses three successive samples to reduce those extra tones."
        prompt="Compare the same distortion with and without anti-aliasing at the same volume. Plot the strongest unwanted tone for each version."
        code={CPP_ADAA}
      />
    </>
  );
};

export default Lab4AdaaDrive;
