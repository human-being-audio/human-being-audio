import { readdirSync, readFileSync } from "node:fs";
import path from "node:path";

// The local fonts that stand in for Anybody and Martian Mono until they load: app/font-fallbacks.css,
// which scripts/font-fallbacks.ts writes from these rules and its measurements in Chromium.

export const FALLBACK_STYLESHEET = "font-fallbacks.css";

// Every stylesheet under app/ but the fallbacks themselves.
export const readStylesheets = (app: string): string[] =>
  readdirSync(app, { recursive: true, withFileTypes: true })
    .filter(
      (entry) =>
        entry.isFile() &&
        entry.name.endsWith(".css") &&
        entry.name !== FALLBACK_STYLESHEET
    )
    .map((entry) =>
      readFileSync(path.join(entry.parentPath, entry.name), "utf-8")
    );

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
export const BOLD_FROM = 550;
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
    [...all.matchAll(pattern)].map((match) => Number(match.groups?.value));
  return {
    stretches: sortedUnique(
      numbers(/font-stretch:\s*(?<value>\d+(?:\.\d+)?)%/gu)
    ),
    weights: sortedUnique([
      400,
      700,
      ...numbers(/font-weight:\s*(?<value>\d+)\b/gu),
      ...numbers(/\bfont:\s*(?<value>\d+)\s/gu),
    ]),
  };
};

interface FallbackBands {
  readonly sans: readonly number[];
  readonly mono: readonly number[];
  readonly weights: readonly number[];
}

const within = (value: number, [low, high]: readonly [number, number]) =>
  value >= low && value <= high;

// What the faces are measured at: each stretch a stylesheet uses that the font covers, and the
// used weights to the nearest WEIGHT_STEP.
const fallbackBands = (used: UsedFontValues): FallbackBands => ({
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

// A face to write: its family, local fonts and ranges, and the stretch and weight it is measured at.
export interface FallbackSlot {
  readonly family: keyof typeof FALLBACK_SOURCES;
  readonly sources: readonly string[];
  readonly stretch: Span;
  readonly weight: Span;
  readonly at: { readonly stretch: number; readonly weight: number };
}

export const fallbackSlots = (used: UsedFontValues): FallbackSlot[] => {
  const bands = fallbackBands(used);
  const sansFamily = "Anybody Fallback";
  const monoFamily = "Martian Mono Fallback";
  const weightSpans = spans(bands.weights, WEIGHT);
  const sans = spans(bands.sans, SANS_STRETCH).flatMap((stretch, i) =>
    weightSpans.map((weight, j): FallbackSlot => {
      const sources = FALLBACK_SOURCES[sansFamily];
      return {
        at: { stretch: bands.sans[i], weight: bands.weights[j] },
        family: sansFamily,
        sources: bands.weights[j] < BOLD_FROM ? sources.regular : sources.bold,
        stretch,
        weight,
      };
    })
  );
  const mono = spans(bands.mono, MONO_STRETCH).map(
    (stretch, i): FallbackSlot => ({
      at: { stretch: bands.mono[i], weight: 400 },
      family: monoFamily,
      sources: FALLBACK_SOURCES[monoFamily],
      stretch,
      weight: WEIGHT,
    })
  );
  return [...sans, ...mono];
};

export interface FallbackFace extends FallbackSlot {
  readonly sizeAdjust: number;
  readonly ascent: number;
  readonly descent: number;
}

// size-adjust scales the local font to the web font's width; the overrides are of the adjusted
// size, so they are divided by it to keep the web font's line box.
export const fallbackFaces = (
  measure: FontMeasure,
  used: UsedFontValues
): FallbackFace[] =>
  fallbackSlots(used).map((slot) => {
    const mono = slot.family === "Martian Mono Fallback";
    const found = (mono ? measure.mono : measure.sans).find(
      (m) => m.stretch === slot.at.stretch && m.weight === slot.at.weight
    );
    if (found === undefined) {
      throw new Error(
        `No measurement at ${slot.at.stretch}% and weight ${slot.at.weight}`
      );
    }
    const metrics = mono ? measure.monoMetrics : measure.sansMetrics;
    return {
      ...slot,
      ascent: metrics.ascent / found.ratio,
      descent: metrics.descent / found.ratio,
      sizeAdjust: found.ratio,
    };
  });

// The stretch and weight ranges a stylesheet of faces declares, in order: what the test compares
// with the ranges the stylesheets as they are would be given.
export const declaredRanges = (css: string): string[] =>
  [
    ...css.matchAll(
      /font-stretch:\s*(?<stretch>[^;]+);\s*font-weight:\s*(?<weight>[^;]+);/gu
    ),
  ].map((match) => `${match.groups?.stretch} / ${match.groups?.weight}`);

const spanText = ([low, high]: Span, unit: string): string =>
  low === high ? `${low}${unit}` : `${low}${unit} ${high}${unit}`;

export const rangeText = (face: FallbackSlot): string =>
  `${spanText(face.stretch, "%")} / ${spanText(face.weight, "")}`;
