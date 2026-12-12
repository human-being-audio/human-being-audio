"use client";

import type { PointerEvent } from "react";
import { useCallback, useEffect, useRef, useState } from "react";

import {
  SAMPLE_RATE,
  evaluateStageH,
  stageZPoint,
  zPointToHzQ,
} from "../dsp-math.ts";
import type { DipoleStage } from "../dsp-math.ts";
import { drawBodeCanvas, drawZPlaneCanvas } from "./field-guide-canvases.ts";
import {
  CPP_DIPOLE,
  CodeExcerpt,
  PlayButton,
  SliderControl,
} from "./guide-primitives.tsx";
import type { SharedLabProps } from "./use-pole-field-audio.ts";

const LAB1_Z_W = 320;
const LAB1_Z_H = 260;
const LAB1_BODE_W = 420;
const LAB1_BODE_H = 260;

type DragTarget = "pole" | "zero" | null;

const INITIAL_DIPOLE: DipoleStage = {
  poleHz: 780,
  poleQ: 7.5,
  zeroHz: 1450,
  zeroQ: 5.5,
};

const Lab1UnitCircle = ({
  activeAudioLab,
  toggleLabAudio,
  postAudioState,
}: SharedLabProps) => {
  const [dipole, setDipole] = useState<DipoleStage>(INITIAL_DIPOLE);
  const [dragTarget, setDragTarget] = useState<DragTarget>(null);
  const lab1ZRef = useRef<HTMLCanvasElement | null>(null);
  const lab1BodeRef = useRef<HTMLCanvasElement | null>(null);

  useEffect(() => {
    postAudioState("lab1", {
      mode: "single",
      source: "reese",
      drive: 0.15,
      drivePos: 2,
      subLock: false,
      makeup: 0.9,
      stages: [dipole],
    });
  }, [dipole, postAudioState]);

  useEffect(() => {
    drawZPlaneCanvas(lab1ZRef.current, LAB1_Z_W, LAB1_Z_H, [dipole], 1, 0);
    drawBodeCanvas(lab1BodeRef.current, LAB1_BODE_W, LAB1_BODE_H, (hz) => {
      const h = evaluateStageH(dipole, hz, SAMPLE_RATE);
      return 20 * Math.log10(Math.max(Math.hypot(h[0], h[1]), 1e-4));
    });
  }, [dipole]);

  const handleLab1Pointer = useCallback(
    (e: PointerEvent<HTMLCanvasElement>, isDown: boolean) => {
      const canvas = lab1ZRef.current;
      if (canvas === null) {
        return;
      }
      const rect = canvas.getBoundingClientRect();
      // Map pointer into logical CSS canvas space (independent of Retina DPR backing store)
      const x = ((e.clientX - rect.left) / Math.max(1, rect.width)) * LAB1_Z_W;
      const y = ((e.clientY - rect.top) / Math.max(1, rect.height)) * LAB1_Z_H;
      const cx = LAB1_Z_W * 0.5;
      const cy = LAB1_Z_H * 0.56;
      const R = Math.min(LAB1_Z_W * 0.32, LAB1_Z_H * 0.35);

      const dx = (x - cx) / R;
      const dy = -(y - cy) / R;
      const r = Math.min(0.992, Math.max(0.12, Math.hypot(dx, dy)));
      const theta = Math.max(
        0.03,
        Math.min(Math.PI - 0.05, Math.abs(Math.atan2(dy, dx)))
      );

      let target = dragTarget;
      if (isDown) {
        const pt = stageZPoint(dipole, SAMPLE_RATE);
        const px = cx + pt.poleR * R * Math.cos(pt.poleTheta);
        const pyPos = cy - pt.poleR * R * Math.sin(pt.poleTheta);
        const pyNeg = cy + pt.poleR * R * Math.sin(pt.poleTheta);
        const zx = cx + pt.zeroR * R * Math.cos(pt.zeroTheta);
        const zyPos = cy - pt.zeroR * R * Math.sin(pt.zeroTheta);
        const zyNeg = cy + pt.zeroR * R * Math.sin(pt.zeroTheta);
        const dPole = Math.min(
          Math.hypot(x - px, y - pyPos),
          Math.hypot(x - px, y - pyNeg)
        );
        const dZero = Math.min(
          Math.hypot(x - zx, y - zyPos),
          Math.hypot(x - zx, y - zyNeg)
        );
        target = dZero < dPole ? "zero" : "pole";
        setDragTarget(target);
        if (typeof canvas.setPointerCapture === "function") {
          canvas.setPointerCapture(e.pointerId);
        }
      }
      if (target === null) {
        return;
      }
      const { hz, q } = zPointToHzQ(r, theta, SAMPLE_RATE);
      setDipole((prev) =>
        target === "pole"
          ? {
              ...prev,
              poleHz: Math.min(8500, Math.max(80, Math.round(hz))),
              poleQ: Number(Math.min(36, Math.max(0.7, q)).toFixed(1)),
            }
          : {
              ...prev,
              zeroHz: Math.min(10_500, Math.max(80, Math.round(hz))),
              zeroQ: Number(Math.min(20, Math.max(0.7, q)).toFixed(1)),
            }
      );
    },
    [dipole, dragTarget]
  );

  const lab1Pt = stageZPoint(dipole, SAMPLE_RATE);

  return (
    <>
      <p className="pf-task">
        Play the bass. Sweep the peak (×) towards the dip (○) at 1,450 Hz.
        Listen for the ring to fade as they meet. Raise the resonance and try
        again.
      </p>
      <div className="fg-chips">
        <PlayButton
          id="lab1"
          sound="bass"
          activeAudioLab={activeAudioLab}
          toggleLabAudio={toggleLabAudio}
        />
        <button
          type="button"
          className="fg-chip"
          onClick={() => {
            setDipole(INITIAL_DIPOLE);
          }}
        >
          Reset
        </button>
      </div>
      <div className="fg-bench__body fg-bench__body--wide">
        <div className="fg-bench__stage">
          <div className="fg-canvas-pair">
            <div className="fg-canvas-box fg-canvas-box--interactive">
              <span className="fg-canvas-label">Drag × or ○</span>
              <canvas
                ref={lab1ZRef}
                width={LAB1_Z_W}
                height={LAB1_Z_H}
                aria-label="Interactive Z-plane unit circle; drag pole or zero"
                onPointerDown={(e) => {
                  handleLab1Pointer(e, true);
                }}
                onPointerMove={(e) => {
                  handleLab1Pointer(e, false);
                }}
                onPointerUp={() => {
                  setDragTarget(null);
                }}
                onPointerCancel={() => {
                  setDragTarget(null);
                }}
              />
            </div>
            <div className="fg-canvas-box">
              <span className="fg-canvas-label">Filter response</span>
              <canvas
                ref={lab1BodeRef}
                width={LAB1_BODE_W}
                height={LAB1_BODE_H}
                aria-label="Live dipole frequency response curve"
              />
            </div>
          </div>

          <div className="fg-readout">
            <div className="fg-stat">
              <span className="fg-stat__k">Pole radius</span>
              <span className="fg-stat__v">{lab1Pt.poleR.toFixed(4)}</span>
            </div>
            <div className="fg-stat">
              <span className="fg-stat__k">Pole angle</span>
              <span className="fg-stat__v">
                {((lab1Pt.poleTheta * 180) / Math.PI).toFixed(1)}°
              </span>
            </div>
            <div className="fg-stat">
              <span className="fg-stat__k">Zero radius</span>
              <span className="fg-stat__v">{lab1Pt.zeroR.toFixed(4)}</span>
            </div>
            <div className="fg-stat">
              <span className="fg-stat__k">Gap to edge</span>
              <span className="fg-stat__v">
                {(1 - lab1Pt.poleR).toFixed(4)}
              </span>
            </div>
          </div>
        </div>

        <div className="fg-bench__controls">
          <SliderControl
            id="l1-phz"
            label="Peak frequency (×)"
            min={80}
            max={8500}
            step={10}
            value={dipole.poleHz}
            displayValue={`${dipole.poleHz} Hz`}
            onChange={(v) => {
              setDipole((d) => ({ ...d, poleHz: v }));
            }}
          />
          <SliderControl
            id="l1-pq"
            label="Resonance"
            min={0.7}
            max={36}
            step={0.1}
            value={dipole.poleQ}
            displayValue={`Q ${dipole.poleQ.toFixed(1)}`}
            onChange={(v) => {
              setDipole((d) => ({ ...d, poleQ: v }));
            }}
          />
          <SliderControl
            id="l1-zhz"
            label="Dip frequency (○)"
            min={80}
            max={10_500}
            step={10}
            value={dipole.zeroHz}
            displayValue={`${dipole.zeroHz} Hz`}
            onChange={(v) => {
              setDipole((d) => ({ ...d, zeroHz: v }));
            }}
          />
          <SliderControl
            id="l1-zq"
            label="Dip sharpness"
            min={0.7}
            max={20}
            step={0.1}
            value={dipole.zeroQ}
            displayValue={`Q ${dipole.zeroQ.toFixed(1)}`}
            onChange={(v) => {
              setDipole((d) => ({ ...d, zeroQ: v }));
            }}
          />
        </div>
      </div>
      <CodeExcerpt
        file="products/pole-field/core/src/response.cpp"
        lines="56-61"
        explanation="The pole makes a peak and the zero makes a dip. The plug-in uses their frequency ratio to shape the response and adds damping as the signal grows."
        prompt="Add a switch to link the peak and dip. Keep their distance in semitones fixed as I sweep the peak. Test both ends of the range."
        code={CPP_DIPOLE}
      />
    </>
  );
};

export default Lab1UnitCircle;
