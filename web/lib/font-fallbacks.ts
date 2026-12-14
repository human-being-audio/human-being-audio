// The local fonts that stand in for Anybody and Martian Mono until they load: app/font-fallbacks.css,
// which scripts/font-fallbacks.ts writes from these rules and its measurements in Chromium.

// Arial's metric twins stand in where Arial isn't installed (Liberation Sans, Arimo); the monospace
// faces all advance 0.6 em, as Menlo does.
export const FALLBACK_SOURCES = {
  "Anybody Fallback": {
    bold: ["Arial Bold", "Arial-BoldMT", "Liberation Sans Bold", "Arimo Bold"],
    regular: ["Arial", "ArialMT", "Liberation Sans", "Arimo"],
  },
  "Martian Mono Fallback": [
    "Menlo",
    "Courier New",
    "Liberation Mono",
    "DejaVu Sans Mono",
  ],
} as const;

// The axes each web font file covers.
const SANS_STRETCH = [50, 150] as const;
const MONO_STRETCH = [75, 112.5] as const;
const WEIGHT = [1, 1000] as const;
// From this weight a sans face stands in with Arial Bold.
const BOLD_FROM = 550;
// Anybody widens about 0.4% for every 10 of weight, so faces 50 apart are within 1% of every
// weight they cover.
const WEIGHT_STEP = 50;

export interface UsedFontValues {
  readonly stretches: readonly number[];
  readonly weights: readonly number[];
}

const sortedUnique = (values: Iterable<number>): number[] =>
  [...new Set(values)].toSorted((a, b) => a - b);

// Every font-stretch (in percent) and font-weight the stylesheets set, with the weights text has
// without one: 400, and 700 for <b> and <strong>.
export const usedFontValues = (css: readonly string[]): UsedFontValues => {
  const all = css.join("\n");
  const numbers = (pattern: RegExp): number[] =>
    [...all.matchAll(pattern)].map((match) => Number(match[1]));
  return {
    stretches: sortedUnique(numbers(/font-stretch:\s*(\d+(?:\.\d+)?)%/gu)),
    weights: sortedUnique([
      400,
      700,
      ...numbers(/font-weight:\s*(\d+)\b/gu),
      ...numbers(/\bfont:\s*(\d+)\s/gu),
    ]),
  };
};

export interface FallbackBands {
  readonly sans: readonly number[];
  readonly mono: readonly number[];
  readonly weights: readonly number[];
}

const within = (value: number, [low, high]: readonly [number, number]) =>
  value >= low && value <= high;

// What the faces are measured at: each stretch a stylesheet uses that the font covers, and the
// used weights to the nearest WEIGHT_STEP.
export const fallbackBands = (used: UsedFontValues): FallbackBands => ({
  mono: used.stretches.filter((s) => within(s, MONO_STRETCH)),
  sans: used.stretches.filter((s) => within(s, SANS_STRETCH)),
  weights: sortedUnique(
    used.weights.map((w) => Math.round(w / WEIGHT_STEP) * WEIGHT_STEP)
  ),
});

type Span = readonly [number, number];

// Ranges that meet halfway between neighbouring centres and together cover the whole axis, so
// every value finds the face measured nearest it.
const spans = (centres: readonly number[], [low, high]: Span): Span[] =>
  centres.map((centre, i) => [
    i === 0 ? low : (centres[i - 1] + centre) / 2,
    i === centres.length - 1 ? high : (centre + centres[i + 1]) / 2,
  ]);

export interface Measured {
  readonly stretch: number;
  readonly weight: number;
  // The web font's width over the local font's, for the same text.
  readonly ratio: number;
}

export interface VerticalMetrics {
  readonly ascent: number;
  readonly descent: number;
}

export interface FontMeasure {
  readonly sans: readonly Measured[];
  readonly mono: readonly Measured[];
  readonly sansMetrics: VerticalMetrics;
  readonly monoMetrics: VerticalMetrics;
}

export interface FallbackFace {
  readonly family: keyof typeof FALLBACK_SOURCES;
  readonly sources: readonly string[];
  readonly stretch: Span;
  readonly weight: Span;
  readonly sizeAdjust: number;
  readonly ascent: number;
  readonly descent: number;
}

const ratioAt = (
  measured: readonly Measured[],
  stretch: number,
  weight: number
): number => {
  const found = measured.find(
    (m) => m.stretch === stretch && m.weight === weight
  );
  if (found === undefined) {
    throw new Error(`No measurement at ${stretch}% and weight ${weight}`);
  }
  return found.ratio;
};

// size-adjust scales the local font to the web font's width; the overrides are of the adjusted
// size, so they are divided by it to keep the web font's line box.
const face = (
  family: FallbackFace["family"],
  sources: readonly string[],
  stretch: Span,
  weight: Span,
  ratio: number,
  metrics: VerticalMetrics
): FallbackFace => ({
  ascent: metrics.ascent / ratio,
  descent: metrics.descent / ratio,
  family,
  sizeAdjust: ratio,
  sources,
  stretch,
  weight,
});

export const fallbackFaces = (
  measure: FontMeasure,
  used: UsedFontValues
): FallbackFace[] => {
  const bands = fallbackBands(used);
  const sansFamily = "Anybody Fallback";
  const monoFamily = "Martian Mono Fallback";
  const weightSpans = spans(bands.weights, WEIGHT);
  const sans = spans(bands.sans, SANS_STRETCH).flatMap((stretch, i) =>
    weightSpans.map((weight, j) => {
      const centre = bands.weights[j];
      const sources = FALLBACK_SOURCES[sansFamily];
      return face(
        sansFamily,
        centre < BOLD_FROM ? sources.regular : sources.bold,
        stretch,
        weight,
        ratioAt(measure.sans, bands.sans[i], centre),
        measure.sansMetrics
      );
    })
  );
  const mono = spans(bands.mono, MONO_STRETCH).map((stretch, i) =>
    face(
      monoFamily,
      FALLBACK_SOURCES[monoFamily],
      stretch,
      WEIGHT,
      ratioAt(measure.mono, bands.mono[i], 400),
      measure.monoMetrics
    )
  );
  return [...sans, ...mono];
};

// The stretch and weight ranges a stylesheet of faces declares, in order: what the test compares
// with the ranges the stylesheets as they are would be given.
export const declaredRanges = (css: string): string[] =>
  [...css.matchAll(/font-stretch:\s*([^;]+);\s*font-weight:\s*([^;]+);/gu)].map(
    (match) => `${match[1]} / ${match[2]}`
  );

export const rangeText = (face: FallbackFace): string => {
  const range = ([low, high]: Span, unit: string): string =>
    low === high ? `${low}${unit}` : `${low}${unit} ${high}${unit}`;
  return `${range(face.stretch, "%")} / ${range(face.weight, "")}`;
};
