"use client";

import type { CSSProperties } from "react";

// studio.json directly, not lib/catalog.ts: the catalogue's product copy stays on the server.
import studio from "../../../../../studio.json" with { type: "json" };
import type { AudioSourceKind } from "./use-pole-field-audio.ts";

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

export const CPP_DIPOLE = `// products/pole-field/core/src/response.cpp:55-70
SectionCoefs sectionCoefs(const SectionSpec& s, double rate) noexcept HBA_NONBLOCKING {
    const double gp = hba::dsp::SvfCoefs::prewarp(static_cast<double>(s.poleHz), rate);
    const double gz = hba::dsp::SvfCoefs::prewarp(static_cast<double>(s.zeroHz), rate);
    const double kp = 1.0 / std::clamp(static_cast<double>(s.poleQ), 0.5, 45.0);
    const double kz = 1.0 / std::clamp(static_cast<double>(s.zeroQ), 0.5, 24.0);
    const double r = gz / gp;
    const double norm = 1.0 / std::max(0.25, r);
    SectionCoefs c;
    c.g = gp;
    c.k = kp;
    c.m0 = norm;
    c.m1 = norm * (r * kz - kp);
    c.m2 = norm * (r * r - 1.0);
    c.bpGain = std::sqrt(kp);
    return c;
}

// The engine's sections and the editor's response are both made from these coefficients.
// Nonlinear passive OTA resonance damping (engine/src/pole_zero.h:87-89):
const double e = v1Lin * (1.0 / 3.2);
const double kAdd = 0.28 * (e * e) / (1.0 + e * e);
const double a1 = 1.0 / (1.0 + g * (g + c.svf.k + kAdd));`;

export const CPP_POLAR = `// products/pole-field/core/src/lattice_eval.cpp:172-201
for (std::size_t s = 0; s < kNumStages; ++s) {
    const auto interpolate = [&](double Section::* field) noexcept HBA_NONBLOCKING {
        return std::exp(linTrilerp(corners_[0].stages[s].*field, corners_[1].stages[s].*field,
                                   corners_[2].stages[s].*field, corners_[3].stages[s].*field,
                                   corners_[4].stages[s].*field, corners_[5].stages[s].*field,
                                   corners_[6].stages[s].*field, corners_[7].stages[s].*field, x, y, z));
    };
    const auto pf = interpolate(&Section::poleHz);
    const auto pq = interpolate(&Section::poleQ);
    const auto zf = interpolate(&Section::zeroHz);
    const auto zq = interpolate(&Section::zeroQ);

    // Alternating binaural spread: even stages shift +stereoOffsetSt, odd stages -stereoOffsetSt,
    // creating balanced L/R spectral energy and wide 3D Z-plane immersion.
    const bool even = (s & 1u) == 0u;
    const double ratio = zf / std::max(pf, 20.0);
    const double warpedRatio = std::pow(ratio, xformExp) * xformPow;
    const double finalPoleQ = std::clamp(pq * resScale, 0.55, 45.0);
    const double finalZeroQ = std::clamp(zq * (0.55 + 0.75 * clampedRes), 0.55, 24.0);

    const auto section = [&](double freqMul) noexcept HBA_NONBLOCKING {
        const double finalPoleHz = std::clamp(pf * freqMul, 30.0, 18500.0);
        const double finalZeroHz = std::clamp(finalPoleHz * warpedRatio, 30.0, 19500.0);
        return SectionSpec{static_cast<float>(finalPoleHz), static_cast<float>(finalPoleQ),
                           static_cast<float>(finalZeroHz), static_cast<float>(finalZeroQ)};
    };
    out.stages[s] = section(even ? freqMulEven : freqMulOdd);
    if (opposite != nullptr)
        opposite->stages[s] = section(even ? freqMulOdd : freqMulEven);
}`;

export const CPP_SUBLOCK = `// products/pole-field/engine/src/engine.cpp:41-45
// Exact 0.00 dB flat LR4 Sub Lock crossover + Dome Hilbert reference alignment:
//   Sub = subFit(LR4_LP(inMono))
//   Pre-lattice high = LR4_HP(in)  (-39 dB at f0/3 -> prevents drive IM in sub band)
//   Post-lattice Mid passes unfiltered at subSplit -> Sub + WetMid == exact 0.00 dB LR4_AP!
//   Post-lattice Side runs LR4_HP(subSplit) so sub band stays < -65 dB strictly mono!`;

export const CPP_ADAA = `// modules/dsp/include/hba/dsp/adaa.h:96-120 (TanhShaper ADAA2)
static double ad1(double u) noexcept HBA_NONBLOCKING {
    const double a = std::abs(u);
    if (a <= 0.5) { // Maclaurin polynomial eliminates cancellation near 0
        const double u2 = u * u;
        double p = 0.0;
        for (std::size_t i = kC1.size(); i-- > 0;) p = p * u2 + kC1[i];
        return u2 * p;
    }
    return a + std::log1p(std::exp(-2.0 * a)) - kLn2;
}
static double ad2(double u) noexcept HBA_NONBLOCKING {
    const double a = std::abs(u);
    // Landen-transformed dilogarithm Li_2(-e^{-2|u|}) gives ~1e-15 seam continuity
    const double x = std::exp(-2.0 * a);
    const double lp = std::log1p(x);
    const double li2Neg = -detail::dilogPosHalf(x / (1.0 + x)) - 0.5 * lp * lp;
    const double val = 0.5 * a * a - kLn2 * a + detail::kPi2Over24 + 0.5 * li2Neg;
    return u < 0.0 ? -val : val;
}`;

export const CPP_BURG = `// products/pole-field/core/src/imprint_lpc.cpp (14th-order Burg's Method LPC)
constexpr int P = 2 * kNumStages;  // order 14 -> 7 conjugate resonant formants
for (int m = 1; m <= P; ++m) {
    double num = 0.0, den = 0.0;
    for (std::size_t i = m; i < n; ++i) {
        num += ef[i] * eb[i - 1];
        den += ef[i] * ef[i] + eb[i - 1] * eb[i - 1];
    }
    // |km| < 1 mathematically guarantees ALL 14 poles stay inside the unit circle!
    const double km = std::clamp(-2.0 * num / den, -0.992, 0.992);
    for (int j = 1; j < m; ++j) nextA[j] = a[j] + km * a[m - j];
    nextA[m] = km;
    a = nextA;
    for (std::size_t i = n - 1; i >= m; --i) {
        const double f = ef[i] + km * eb[i - 1];
        const double b = eb[i - 1] + km * ef[i];
        ef[i] = f; eb[i] = b;
    }
}
// Then solve z^14 + a[1]z^13 + ... + a[14] = 0 via Durand-Kerner complex iteration`;

type SliderStyle = CSSProperties & {
  "--attr-min": number;
  "--attr-max": number;
  "--control-value": number;
};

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
}: SliderControlProps) => {
  const styleVars: SliderStyle = {
    "--attr-min": min,
    "--attr-max": max,
    "--control-value": value,
  };
  return (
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
        style={styleVars}
        aria-valuetext={displayValue}
        onChange={(e) => {
          onChange(Number(e.target.value));
        }}
      />
    </div>
  );
};

export interface CodeExcerptProps {
  file: string;
  lines: string;
  code: string;
}

export const CodeExcerpt = ({ file, lines, code }: CodeExcerptProps) => {
  const href = `${REPO}/blob/main/${file}#L${lines.replaceAll("-", "-L")}`;
  return (
    <div className="fg-code-card">
      <div className="fg-code-card__bar">
        <span>
          {file} · L{lines}
        </span>
        <a href={href} target="_blank" rel="noopener noreferrer">
          View exact C++ on GitHub ↗
        </a>
      </div>
      <pre>
        <code>{code}</code>
      </pre>
    </div>
  );
};
