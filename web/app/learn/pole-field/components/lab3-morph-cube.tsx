"use client";

import type { KeyboardEvent, PointerEvent } from "react";
import { useCallback, useEffect, useMemo, useRef, useState } from "react";

import {
  FACTORY_CUBES,
  SAMPLE_RATE,
  evaluateMagnitudeDb,
  resolveLattice,
} from "../dsp-math.ts";
import {
  drawBodeCanvas,
  drawLab3MorphPadCanvas,
  drawZPlaneCanvas,
} from "./field-guide-canvases.ts";
import {
  CPP_SUBLOCK,
  Choices,
  CodeExcerpt,
  PlayButton,
  RECIPES,
  SliderControl,
} from "./guide-primitives.tsx";
import type {
  AudioSourceKind,
  SharedLabProps,
} from "./use-pole-field-audio.ts";

const LAB3_PAD_W = 520;
const LAB3_PAD_H = 210;
const LAB3_Z_W = 260;
const LAB3_Z_H = 220;
const LAB3_BODE_W = 360;
const LAB3_BODE_H = 220;

const CUBE_OPTIONS = FACTORY_CUBES.map(
  (cube, index) => [index, cube.name] as const
);
const TOPOLOGY_OPTIONS = [
  [0, "Serial"],
  [1, "Hybrid"],
  [2, "Parallel"],
] as const;
const DRIVE_POS_OPTIONS = [
  [0, "Before"],
  [1, "Between"],
  [2, "After"],
] as const;
const AUDIO_SOURCE_OPTIONS: readonly (readonly [AudioSourceKind, string])[] = [
  ["reese", "Bass"],
  ["chord", "Chord"],
  ["drums", "Break"],
];
const STAGE_COUNT_OPTIONS: readonly (readonly [number, string])[] = [
  [2, "4"],
  [4, "8"],
  [6, "12"],
  [7, "14"],
];

const Lab3MorphCube = ({
  activeAudioLab,
  toggleLabAudio,
  postAudioState,
}: SharedLabProps) => {
  const [cubeIndex, setCubeIndex] = useState(0);
  const [morphX, setMorphX] = useState(0.24);
  const [morphY, setMorphY] = useState(0.32);
  const [morphZ, setMorphZ] = useState(0.15);
  const [res, setRes] = useState(0.55);
  const [topology, setTopology] = useState(0);
  const [stagesCount, setStagesCount] = useState(7);
  const [drive, setDrive] = useState(0.38);
  const [drivePos, setDrivePos] = useState(1);
  const [subLock, setSubLock] = useState(true);
  const [audioSource, setAudioSource] = useState<AudioSourceKind>("reese");

  const lab3PadRef = useRef<HTMLCanvasElement | null>(null);
  const lab3ZRef = useRef<HTMLCanvasElement | null>(null);
  const lab3BodeRef = useRef<HTMLCanvasElement | null>(null);
  const padDraggingRef = useRef(false);

  const lab3Lattice = useMemo(
    () =>
      resolveLattice({
        cubeIndex,
        morphX,
        morphY,
        morphZ,
        resAmount: res,
        activeStages: stagesCount,
        topology,
      }),
    [cubeIndex, morphX, morphY, morphZ, res, stagesCount, topology]
  );

  useEffect(() => {
    postAudioState("lab3", {
      mode: "lattice",
      source: audioSource,
      topology,
      activeStages: stagesCount,
      drive,
      drivePos,
      subLock,
      makeup: lab3Lattice.makeupLinear,
      stages: lab3Lattice.stages,
    });
  }, [
    audioSource,
    topology,
    stagesCount,
    drive,
    drivePos,
    subLock,
    lab3Lattice,
    postAudioState,
  ]);

  useEffect(() => {
    drawLab3MorphPadCanvas(
      lab3PadRef.current,
      LAB3_PAD_W,
      LAB3_PAD_H,
      morphX,
      morphY
    );
    drawZPlaneCanvas(
      lab3ZRef.current,
      LAB3_Z_W,
      LAB3_Z_H,
      lab3Lattice.stages,
      stagesCount
    );
    drawBodeCanvas(lab3BodeRef.current, LAB3_BODE_W, LAB3_BODE_H, (hz) =>
      evaluateMagnitudeDb(lab3Lattice, stagesCount, topology, hz, SAMPLE_RATE)
    );
  }, [morphX, morphY, lab3Lattice, stagesCount, topology]);

  const handlePadPointer = useCallback(
    (e: PointerEvent<HTMLCanvasElement>, isDown: boolean) => {
      const pad = lab3PadRef.current;
      if (pad === null) {
        return;
      }
      if (isDown) {
        padDraggingRef.current = true;
        if (typeof pad.setPointerCapture === "function") {
          pad.setPointerCapture(e.pointerId);
        }
      }
      if (!padDraggingRef.current) {
        return;
      }
      const rect = pad.getBoundingClientRect();
      // Map pointer into logical CSS canvas space (independent of Retina DPR backing store)
      const cx =
        ((e.clientX - rect.left) / Math.max(1, rect.width)) * LAB3_PAD_W;
      const cy =
        ((e.clientY - rect.top) / Math.max(1, rect.height)) * LAB3_PAD_H;
      const nx = Math.max(
        0,
        Math.min(1, (cx - 14) / Math.max(1, LAB3_PAD_W - 28))
      );
      const ny = Math.max(
        0,
        Math.min(1, (cy - 14) / Math.max(1, LAB3_PAD_H - 28))
      );
      setMorphX(Number(nx.toFixed(3)));
      setMorphY(Number(ny.toFixed(3)));
    },
    []
  );

  const handlePadKeyDown = useCallback((e: KeyboardEvent<HTMLInputElement>) => {
    const step = e.shiftKey ? 0.01 : 0.05;
    switch (e.key) {
      case "ArrowLeft": {
        e.preventDefault();
        setMorphX((v) => Number(Math.max(0, v - step).toFixed(3)));
        break;
      }
      case "ArrowRight": {
        e.preventDefault();
        setMorphX((v) => Number(Math.min(1, v + step).toFixed(3)));
        break;
      }
      case "ArrowUp": {
        e.preventDefault();
        setMorphY((v) => Number(Math.max(0, v - step).toFixed(3)));
        break;
      }
      case "ArrowDown": {
        e.preventDefault();
        setMorphY((v) => Number(Math.min(1, v + step).toFixed(3)));
        break;
      }
      case "Home": {
        e.preventDefault();
        setMorphX(0);
        setMorphY(0);
        break;
      }
      case "End": {
        e.preventDefault();
        setMorphX(1);
        setMorphY(1);
        break;
      }
      default: {
        break;
      }
    }
  }, []);

  const currentCube = FACTORY_CUBES[cubeIndex];
  const face = morphZ >= 0.5 ? 4 : 0;

  return (
    <>
      <p className="pf-task">
        Play the cube. Drag from Vocal chew to Metal ridge and listen for the
        vowel turning metallic. Sub Lock routes the lows around the filter.
        Switch it off and repeat the move.
      </p>
      <div className="fg-chips">
        <PlayButton
          id="lab3"
          sound="cube"
          activeAudioLab={activeAudioLab}
          toggleLabAudio={toggleLabAudio}
        />
        <button
          type="button"
          className="fg-chip"
          aria-pressed={subLock}
          onClick={() => {
            setSubLock((v) => !v);
          }}
        >
          Sub Lock {subLock ? "on" : "off"}
        </button>
      </div>
      <div className="fg-bench__body fg-bench__body--split">
        <div className="fg-bench__stage">
          <div className="fg-canvas-box fg-canvas-box--interactive">
            <span className="fg-canvas-label">
              {currentCube.name} · drag or use arrows
            </span>
            <div className="pf-corners">
              <span>{currentCube.cornerNames[face]}</span>
              <span>{currentCube.cornerNames[face + 1]}</span>
            </div>
            <input
              type="range"
              min={0}
              max={100}
              value={Math.round(morphX * 100)}
              aria-label={`Interactive 2D XY morph pad for ${currentCube.name}; use arrow keys to adjust Morph X and Y`}
              aria-valuetext={`X ${Math.round(morphX * 100)}%, Y ${Math.round(morphY * 100)}%`}
              className="pf-pad-keyboard"
              onKeyDown={handlePadKeyDown}
              onChange={(e) => {
                setMorphX(Number((Number(e.target.value) / 100).toFixed(3)));
              }}
            />
            <canvas
              ref={lab3PadRef}
              width={LAB3_PAD_W}
              height={LAB3_PAD_H}
              aria-hidden="true"
              onPointerDown={(e) => {
                handlePadPointer(e, true);
              }}
              onPointerMove={(e) => {
                handlePadPointer(e, false);
              }}
              onPointerUp={() => {
                padDraggingRef.current = false;
              }}
              onPointerCancel={() => {
                padDraggingRef.current = false;
              }}
            />
            <div className="pf-corners">
              <span>{currentCube.cornerNames[face + 2]}</span>
              <span>{currentCube.cornerNames[face + 3]}</span>
            </div>
          </div>
          <div className="pf-morph">
            <SliderControl
              id="l3-x"
              label="Morph X"
              min={0}
              max={1}
              step={0.01}
              value={morphX}
              displayValue={`${Math.round(morphX * 100)}%`}
              onChange={setMorphX}
            />
            <SliderControl
              id="l3-y"
              label="Morph Y"
              min={0}
              max={1}
              step={0.01}
              value={morphY}
              displayValue={`${Math.round(morphY * 100)}%`}
              onChange={setMorphY}
            />
            <SliderControl
              id="l3-z"
              label="Morph Z · front to back"
              min={0}
              max={1}
              step={0.01}
              value={morphZ}
              displayValue={`${Math.round(morphZ * 100)}%`}
              onChange={setMorphZ}
            />
          </div>
          <div className="fg-canvas-pair">
            <div className="fg-canvas-box">
              <span className="fg-canvas-label">Poles (×) and zeros (○)</span>
              <canvas
                ref={lab3ZRef}
                width={LAB3_Z_W}
                height={LAB3_Z_H}
                aria-label={`Positions of ${stagesCount * 2} poles and zeros`}
              />
            </div>
            <div className="fg-canvas-box">
              <span className="fg-canvas-label">Filter response</span>
              <canvas
                ref={lab3BodeRef}
                width={LAB3_BODE_W}
                height={LAB3_BODE_H}
                aria-label="Frequency response of the filter"
              />
            </div>
          </div>
        </div>

        <div className="fg-bench__controls">
          <fieldset>
            <legend>Starting sounds</legend>
            <div className="fg-chips">
              {RECIPES.map((r) => (
                <button
                  key={r.name}
                  type="button"
                  className="fg-chip"
                  onClick={() => {
                    setCubeIndex(r.cubeIndex);
                    setMorphX(r.morphX);
                    setMorphY(r.morphY);
                    setMorphZ(r.morphZ);
                    setRes(r.res);
                    setTopology(r.topology);
                    setStagesCount(r.stages);
                    setDrive(r.drive);
                    setDrivePos(r.drivePos);
                    setAudioSource(r.source);
                  }}
                >
                  {r.name}
                </button>
              ))}
            </div>
          </fieldset>
          <Choices
            label="Sound going in"
            options={AUDIO_SOURCE_OPTIONS}
            value={audioSource}
            onChange={setAudioSource}
          />
          <Choices
            label="Filter cube"
            options={CUBE_OPTIONS}
            value={cubeIndex}
            onChange={setCubeIndex}
          />
          <Choices
            label="Filter routing"
            options={TOPOLOGY_OPTIONS}
            value={topology}
            onChange={setTopology}
          />
          <Choices
            label="Number of poles"
            options={STAGE_COUNT_OPTIONS}
            value={stagesCount}
            onChange={setStagesCount}
          />
          <SliderControl
            id="l3-res"
            label="Resonance"
            min={0}
            max={1}
            step={0.01}
            value={res}
            displayValue={`${Math.round(res * 100)}%`}
            onChange={setRes}
          />
          <SliderControl
            id="l3-drive"
            label="Drive"
            min={0}
            max={1}
            step={0.01}
            value={drive}
            displayValue={`${Math.round(drive * 100)}%`}
            onChange={setDrive}
          />
          <Choices
            label="Drive position"
            options={DRIVE_POS_OPTIONS}
            value={drivePos}
            onChange={setDrivePos}
          />
        </div>
      </div>
      <CodeExcerpt
        file="products/pole-field/engine/src/engine.cpp"
        lines="519-525"
        explanation="Sub Lock sends the low frequencies around the moving filter. This browser example uses a simplified split. The plug-in splits both channels, then combines the lows in mono."
        prompt="Add a button to hear only the protected low end. When I release it, restore the normal output without a click."
        code={CPP_SUBLOCK}
      />
    </>
  );
};

export default Lab3MorphCube;
