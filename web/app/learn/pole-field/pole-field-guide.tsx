"use client";

import type { ReactNode } from "react";

import type { Excerpts } from "../../../lib/source-quotes-fs.ts";
import { ExcerptsContext } from "./components/guide-primitives.tsx";
import Lab1UnitCircle from "./components/lab1-unit-circle.tsx";
import Lab2MorphStability from "./components/lab2-morph-stability.tsx";
import Lab3MorphCube from "./components/lab3-morph-cube.tsx";
import Lab4AdaaDrive from "./components/lab4-adaa-drive.tsx";
import Lab5BurgImprint from "./components/lab5-burg-imprint.tsx";
import { usePoleFieldAudio } from "./components/use-pole-field-audio.ts";

import "./experiments.css";

interface ExperimentProps {
  children: ReactNode;
  title: string;
  error: string | null;
  onClose: () => void;
}

const Experiment = ({ children, title, onClose, error }: ExperimentProps) => (
  <details
    name="pole-field-experiments"
    onToggle={(event) => {
      const panel = event.currentTarget;
      if (event.target !== panel) {
        return;
      }
      if (!panel.open) {
        onClose();
        return;
      }
      // Closing the previous panel above this one can move the new title off screen.
      if (panel.getBoundingClientRect().top < 0) {
        panel.scrollIntoView({ block: "start", behavior: "instant" });
      }
    }}
  >
    <summary>{title}</summary>
    <div className="pf-panel">
      {error !== null && <p role="alert">{error}</p>}
      {children}
    </div>
  </details>
);

const PoleFieldGuide = ({ excerpts }: { readonly excerpts: Excerpts }) => {
  const { stopAllAudio, audioError, ...audio } = usePoleFieldAudio();

  const panel = { onClose: stopAllAudio, error: audioError };
  return (
    <ExcerptsContext value={excerpts}>
      <div className="pf-experiments">
        <Experiment title="Move the filter" {...panel}>
          <Lab3MorphCube {...audio} />
        </Experiment>
        <Experiment title="Borrow a sound" {...panel}>
          <Lab5BurgImprint {...audio} />
        </Experiment>
        <Experiment title="Shape one peak" {...panel}>
          <Lab1UnitCircle {...audio} />
        </Experiment>
        <Experiment title="Follow the sweep" {...panel}>
          <Lab2MorphStability />
        </Experiment>
        <Experiment title="Clean up distortion" {...panel}>
          <Lab4AdaaDrive {...audio} />
        </Experiment>
      </div>
    </ExcerptsContext>
  );
};

export default PoleFieldGuide;
