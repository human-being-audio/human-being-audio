"use client";

import { createContext, use } from "react";

import type { ExcerptName } from "../../../../lib/pole-field-excerpts.ts";
import type { Excerpts } from "../../../../lib/source-quotes-fs.ts";
import type {
  AudioLabId,
  AudioSourceKind,
  SharedLabProps,
} from "./use-pole-field-audio.ts";

// The C++ the labs quote, which the page finds in the repository when it is built.
export const ExcerptsContext = createContext<Excerpts | null>(null);

export interface LatticeRecipe {
  name: string;
  cubeIndex: number;
  morphX: number;
  morphY: number;
  morphZ: number;
  res: number;
  topology: number;
  stages: number;
  drive: number;
  drivePos: number;
  source: AudioSourceKind;
}

export const RECIPES: readonly LatticeRecipe[] = [
  {
    name: "Liquid Neuro Chew",
    cubeIndex: 0,
    morphX: 0.22,
    morphY: 0.35,
    morphZ: 0.15,
    res: 0.56,
    topology: 0,
    stages: 7,
    drive: 0.42,
    drivePos: 1,
    source: "reese",
  },
  {
    name: "Talking Vowel Morph",
    cubeIndex: 1,
    morphX: 0.48,
    morphY: 0.18,
    morphZ: 0.25,
    res: 0.62,
    topology: 0,
    stages: 7,
    drive: 0.28,
    drivePos: 1,
    source: "reese",
  },
  {
    name: "Hollow Phase Razor",
    cubeIndex: 2,
    morphX: 0.68,
    morphY: 0.52,
    morphZ: 0.4,
    res: 0.48,
    topology: 1,
    stages: 7,
    drive: 0.35,
    drivePos: 1,
    source: "chord",
  },
  {
    name: "Parallel Formant Choir",
    cubeIndex: 1,
    morphX: 0.15,
    morphY: 0.72,
    morphZ: 0.1,
    res: 0.72,
    topology: 2,
    stages: 7,
    drive: 0.32,
    drivePos: 1,
    source: "drums",
  },
];

interface ChoicesProps<T extends number | string> {
  label: string;
  options: readonly (readonly [T, string])[];
  value: T;
  onChange: (value: T) => void;
}

export const Choices = <T extends number | string>({
  label,
  options,
  value,
  onChange,
}: ChoicesProps<T>) => (
  <fieldset>
    <legend>{label}</legend>
    <div className="fg-chips">
      {options.map(([id, name]) => (
        <button
          key={id}
          type="button"
          className="fg-chip"
          aria-pressed={value === id}
          onClick={() => {
            onChange(id);
          }}
        >
          {name}
        </button>
      ))}
    </div>
  </fieldset>
);

interface PlayButtonProps extends Pick<
  SharedLabProps,
  "activeAudioLab" | "toggleLabAudio"
> {
  id: AudioLabId;
  sound: string;
}

export const PlayButton = ({
  id,
  sound,
  activeAudioLab,
  toggleLabAudio,
}: PlayButtonProps) => (
  <button
    type="button"
    className="fg-chip fg-chip--play"
    aria-pressed={activeAudioLab === id}
    onClick={() => {
      toggleLabAudio(id);
    }}
  >
    {activeAudioLab === id ? "Stop" : "Play"} {sound}
  </button>
);

export interface SliderControlProps {
  id: string;
  label: string;
  value: number;
  min: number;
  max: number;
  step: number;
  displayValue: string;
  onChange: (value: number) => void;
}

export const SliderControl = ({
  id,
  label,
  value,
  min,
  max,
  step,
  displayValue,
  onChange,
}: SliderControlProps) => (
  <div className="fg-slider-row">
    <div className="fg-slider-row__head">
      <label htmlFor={id}>{label}</label>
      <output htmlFor={id}>{displayValue}</output>
    </div>
    <input
      id={id}
      type="range"
      className="fg-slider"
      min={min}
      max={max}
      step={step}
      value={value}
      aria-valuetext={displayValue}
      onChange={(e) => {
        onChange(Number(e.target.value));
      }}
    />
  </div>
);

interface CodeExcerptProps {
  name: ExcerptName;
  explanation: string;
  prompt: string;
}

export const CodeExcerpt = ({
  name,
  explanation,
  prompt,
}: CodeExcerptProps) => {
  const excerpt = use(ExcerptsContext)?.[name];
  if (excerpt === undefined) {
    throw new Error("A lab shows its code only inside the guide");
  }
  return (
    <details className="pf-source">
      <summary>View the source</summary>
      <p>{explanation}</p>
      <pre>
        <code>{excerpt.code}</code>
      </pre>
      <a href={excerpt.href} target="_blank" rel="noopener noreferrer">
        {excerpt.file} · lines {excerpt.lines} ↗
      </a>
      <p>
        <strong>Ask a coding assistant</strong> “{prompt}”
      </p>
    </details>
  );
};
