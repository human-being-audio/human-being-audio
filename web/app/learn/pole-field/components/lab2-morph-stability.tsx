"use client";

import { useEffect, useMemo, useRef, useState } from "react";

import {
  SAMPLE_RATE,
  compareCartesianVsPolar,
  evaluateStageH,
} from "../dsp-math.ts";
import {
  drawBodeCanvas,
  drawLab2TrajectoryCanvas,
} from "./field-guide-canvases.ts";
import { CPP_POLAR, CodeExcerpt, SliderControl } from "./guide-primitives.tsx";

const LAB2_Z_W = 320;
const LAB2_Z_H = 240;
const LAB2_BODE_W = 420;
const LAB2_BODE_H = 240;

const Lab2MorphStability = () => {
  const [morphT, setMorphT] = useState(0.5);
  const lab2ZRef = useRef<HTMLCanvasElement | null>(null);
  const lab2BodeRef = useRef<HTMLCanvasElement | null>(null);

  const lab2Data = useMemo(() => compareCartesianVsPolar(morphT), [morphT]);

  useEffect(() => {
    drawLab2TrajectoryCanvas(lab2ZRef.current, LAB2_Z_W, LAB2_Z_H, lab2Data);
    drawBodeCanvas(
      lab2BodeRef.current,
      LAB2_BODE_W,
      LAB2_BODE_H,
      (hz) => {
        const st = {
          poleHz: lab2Data.polar.hz,
          poleQ: lab2Data.polar.q,
          zeroHz: lab2Data.polar.hz * 0.45,
          zeroQ: 1.2,
        };
        const h = evaluateStageH(st, hz, SAMPLE_RATE);
        return 20 * Math.log10(Math.max(Math.hypot(h[0], h[1]), 1e-4));
      },
      "#38d9a9",
      (hz) => {
        const st = {
          poleHz: lab2Data.cartesian.hz,
          poleQ: lab2Data.cartesian.q,
          zeroHz: lab2Data.cartesian.hz * 0.45,
          zeroQ: 1.2,
        };
        const h = evaluateStageH(st, hz, SAMPLE_RATE);
        return 20 * Math.log10(Math.max(Math.hypot(h[0], h[1]), 1e-4));
      }
    );
  }, [lab2Data]);

  return (
    <>
      <p className="pf-task">
        Move the slider from the left edge to halfway. Watch the dashed red peak
        flatten while the green one stays sharp. That narrow peak lets a sweep
        carry a melody.
      </p>
      <div className="fg-bench__body fg-bench__body--wide">
        <div className="fg-bench__stage">
          <div className="fg-canvas-pair">
            <div className="fg-canvas-box">
              <span className="fg-canvas-label">Two paths</span>
              <canvas
                ref={lab2ZRef}
                width={LAB2_Z_W}
                height={LAB2_Z_H}
                aria-label="The curved path stays near the edge of the circle"
              />
            </div>
            <div className="fg-canvas-box">
              <span className="fg-canvas-label">Filter response</span>
              <canvas
                ref={lab2BodeRef}
                width={LAB2_BODE_W}
                height={LAB2_BODE_H}
                aria-label="The peak is narrower on the curved path"
              />
            </div>
          </div>
        </div>

        <div className="fg-bench__controls">
          <SliderControl
            id="l2-t"
            label="Sweep position"
            min={0}
            max={1}
            step={0.01}
            value={morphT}
            displayValue={`${Math.round(morphT * 100)}%`}
            onChange={setMorphT}
          />
          <div className="fg-readout">
            <div className="fg-stat">
              <span className="fg-stat__k">Curve</span>
              <span className="fg-stat__v pf-curve">
                {Math.round(lab2Data.polar.hz)} Hz
                <br /> Q {lab2Data.polar.q.toFixed(1)}
              </span>
            </div>
            <div className="fg-stat">
              <span className="fg-stat__k">Straight line</span>
              <span className="fg-stat__v pf-straight">
                {Math.round(lab2Data.cartesian.hz)} Hz
                <br /> Q {lab2Data.cartesian.q.toFixed(1)}
              </span>
            </div>
          </div>
          <p>Pole Field follows the curve. Higher Q means a narrower peak.</p>
        </div>
      </div>
      <CodeExcerpt
        file="products/pole-field/core/src/lattice_eval.cpp"
        lines="173-180"
        explanation="Q measures how narrow the peak is. Pole Field blends pitch and Q separately across eight corners. Equal steps in pitch cover equal musical intervals."
        prompt="Make a slow sweep from 220 Hz to 5,200 Hz. Keep Q at 26 and check that the halfway point is about 1,070 Hz."
        code={CPP_POLAR}
      />
    </>
  );
};

export default Lab2MorphStability;
