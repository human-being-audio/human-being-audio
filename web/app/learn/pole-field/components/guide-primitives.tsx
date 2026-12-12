"use client";

// studio.json directly, not lib/catalog.ts: the catalogue's product copy stays on the server.
import studio from "../../../../../studio.json" with { type: "json" };
import type {
  AudioLabId,
  AudioSourceKind,
  SharedLabProps,
} from "./use-pole-field-audio.ts";

export const REPO = studio.repository;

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

export const CPP_DIPOLE = `// products/pole-field/core/src/response.cpp:56-61
const double gp = hba::dsp::SvfCoefs::prewarp(static_cast<double>(s.poleHz), rate);
const double gz = hba::dsp::SvfCoefs::prewarp(static_cast<double>(s.zeroHz), rate);
const double kp = 1.0 / std::clamp(static_cast<double>(s.poleQ), 0.5, 45.0);
const double kz = 1.0 / std::clamp(static_cast<double>(s.zeroQ), 0.5, 24.0);
const double r = gz / gp;
const double norm = 1.0 / std::max(0.25, r);

// Resonance damping (engine/src/pole_zero.h:87-89):
const double e = v1Lin * (1.0 / 3.2);
const double kAdd = 0.28 * (e * e) / (1.0 + e * e);
const double a1 = 1.0 / (1.0 + g * (g + c.svf.k + kAdd));`;

export const CPP_POLAR = `// products/pole-field/core/src/lattice_eval.cpp:158-163
const auto pf = logTrilerp(corner(0).stages[s].poleHz, corner(1).stages[s].poleHz, corner(2).stages[s].poleHz,
                           corner(3).stages[s].poleHz, corner(4).stages[s].poleHz, corner(5).stages[s].poleHz,
                           corner(6).stages[s].poleHz, corner(7).stages[s].poleHz, x, y, z);
const auto pq = logTrilerp(corner(0).stages[s].poleQ, corner(1).stages[s].poleQ, corner(2).stages[s].poleQ,
                           corner(3).stages[s].poleQ, corner(4).stages[s].poleQ, corner(5).stages[s].poleQ,
                           corner(6).stages[s].poleQ, corner(7).stages[s].poleQ, x, y, z);`;

export const CPP_SUBLOCK = `// products/pole-field/engine/src/engine.cpp:519-525
double loL = 0.0, hiL = 0.0, loR = 0.0, hiR = 0.0;
subSplit[0].process(splitCoefs, inL, loL, hiL);
subSplit[1].process(splitCoefs, inR, loR, hiR);

const double feedL = (1.0 - sSubLock) * inL + sSubLock * hiL;
const double feedR = (1.0 - sSubLock) * inR + sSubLock * hiR;
const double subMono = sSubLock * subFit.processCosSin(0.5 * (loL + loR), cFit, sFit);`;

export const CPP_ADAA = `// modules/dsp/include/hba/dsp/adaa.h:464-471
const double f2_0 = Shaper::ad2(x0);
const double diff01 = x0 - x1_;
const double d1_0 = std::abs(diff01) > kEps1 ? (f2_0 - f2_1_) / diff01 : Shaper::ad1(0.5 * (x0 + x1_));

const double diff02 = x0 - x2_;
double y = 0.0;
if (std::abs(diff02) > kEps2) {
    y = 2.0 * (d1_0 - d1_1_) / diff02;`;

export const CPP_BURG = `// products/pole-field/core/src/imprint_lpc.cpp:123-131
for (int m = 1; m <= P; ++m) {
    double num = 0.0, den = 0.0;
    for (std::size_t i = static_cast<std::size_t>(m); i < n; ++i) {
        num += ef[i] * eb[i - 1];
        den += ef[i] * ef[i] + eb[i - 1] * eb[i - 1];
    }
    if (den < 1.0e-18)
        break;
    const double km = std::clamp(-2.0 * num / den, -0.992, 0.992);`;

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
  file: string;
  lines: string;
  code: string;
  explanation: string;
  prompt: string;
}

export const CodeExcerpt = ({
  file,
  lines,
  code,
  explanation,
  prompt,
}: CodeExcerptProps) => {
  const href = `${REPO}/blob/main/${file}#L${lines.replaceAll("-", "-L")}`;
  return (
    <details className="pf-source">
      <summary>View the source</summary>
      <p>{explanation}</p>
      <pre>
        <code>{code}</code>
      </pre>
      <a href={href} target="_blank" rel="noopener noreferrer">
        {file} · lines {lines} ↗
      </a>
      <p>
        <strong>Ask a coding assistant</strong> “{prompt}”
      </p>
    </details>
  );
};
