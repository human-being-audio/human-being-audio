import type { SourceQuote } from "./source-quotes.ts";

// The C++ the Pole Field guide shows, word for word. The first part is what the page links to; a part after it needs
// a note to say what it is.
export type ExcerptPart = Extract<SourceQuote, { readonly lines: string }> & {
  readonly note?: string;
};

type Parts = readonly [
  ExcerptPart,
  ...(ExcerptPart & { readonly note: string })[],
];

export const POLE_FIELD_EXCERPTS = {
  adaa: [
    {
      file: "modules/dsp/include/hba/dsp/adaa.h",
      lines: `const double f2_0 = Shaper::ad2(x0);
const double diff01 = x0 - x1_;
const double d1_0 = std::abs(diff01) > kEps1 ? (f2_0 - f2_1_) / diff01 : Shaper::ad1(0.5 * (x0 + x1_));

const double diff02 = x0 - x2_;
double y = 0.0;
if (std::abs(diff02) > kEps2) {
    y = 2.0 * (d1_0 - d1_1_) / diff02;`,
    },
  ],
  burg: [
    {
      file: "products/pole-field/core/src/imprint_lpc.cpp",
      lines: `for (int m = 1; m <= P; ++m) {
    double num = 0.0, den = 0.0;
    for (std::size_t i = static_cast<std::size_t>(m); i < n; ++i) {
        num += ef[i] * eb[i - 1];
        den += ef[i] * ef[i] + eb[i - 1] * eb[i - 1];
    }
    if (den < 1.0e-18)
        break;
    const double km = std::clamp(-2.0 * num / den, -0.992, 0.992);`,
    },
  ],
  dipole: [
    {
      file: "products/pole-field/core/src/response.cpp",
      lines: `const double gp = hba::dsp::SvfCoefs::prewarp(static_cast<double>(s.poleHz), rate);
const double gz = hba::dsp::SvfCoefs::prewarp(static_cast<double>(s.zeroHz), rate);
const double kp = 1.0 / std::clamp(static_cast<double>(s.poleQ), 0.5, 45.0);
const double kz = 1.0 / std::clamp(static_cast<double>(s.zeroQ), 0.5, 24.0);
const double r = gz / gp;
const double norm = 1.0 / std::max(0.25, r);`,
    },
    {
      note: "Resonance damping",
      file: "products/pole-field/engine/src/pole_zero.h",
      lines: `const double e = v1Lin * (1.0 / 3.2);
const double kAdd = 0.28 * (e * e) / (1.0 + e * e);
const double a1 = 1.0 / (1.0 + g * (g + c.svf.k + kAdd));`,
    },
  ],
  polar: [
    {
      file: "products/pole-field/core/src/lattice_eval.cpp",
      lines: `const auto interpolate = [&](double Section::* field) noexcept HBA_NONBLOCKING {
    return std::exp(linTrilerp(corners_[0].stages[s].*field, corners_[1].stages[s].*field,
                               corners_[2].stages[s].*field, corners_[3].stages[s].*field,
                               corners_[4].stages[s].*field, corners_[5].stages[s].*field,
                               corners_[6].stages[s].*field, corners_[7].stages[s].*field, x, y, z));
};
const auto pf = interpolate(&Section::poleHz);
const auto pq = interpolate(&Section::poleQ);`,
    },
  ],
  subLock: [
    {
      file: "products/pole-field/engine/src/engine.cpp",
      lines: `double loL = 0.0, hiL = 0.0, loR = 0.0, hiR = 0.0;
subSplit[0].process(splitCoefs, inL, loL, hiL);
subSplit[1].process(splitCoefs, inR, loR, hiR);

const double feedL = (1.0 - sSubLock) * inL + sSubLock * hiL;
const double feedR = (1.0 - sSubLock) * inR + sSubLock * hiR;
const double subMono = sSubLock * subFit.processCosSin(0.5 * (loL + loR), cFit, sFit);`,
    },
  ],
} as const satisfies Record<string, Parts>;

export type ExcerptName = keyof typeof POLE_FIELD_EXCERPTS;
