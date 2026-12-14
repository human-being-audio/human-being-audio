import { readdirSync, readFileSync } from "node:fs";
import path from "node:path";

// The local fonts that stand in for Anybody and Martian Mono until they load: app/font-fallbacks.css,
// which scripts/font-fallbacks.ts writes from these rules and its measurements in Chromium.

export const FALLBACK_STYLESHEET = "font-fallbacks.css";

// Every stylesheet under app/ but the fallbacks themselves.
export const stylesheetFiles = (app: string): string[] =>
  readdirSync(app, { recursive: true, withFileTypes: true })
    .filter(
      (entry) =>
        entry.isFile() &&
        entry.name.endsWith(".css") &&
        entry.name !== FALLBACK_STYLESHEET
    )
    .map((entry) => path.join(entry.parentPath, entry.name));

export const readStylesheets = (app: string): string[] =>
  stylesheetFiles(app).map((file) => readFileSync(file, "utf-8"));

export type WebFont = "Anybody" | "Martian Mono";

// Local fonts that stand in for a web font, sized to it. Chrome finds a local() font by its full or
// PostScript name only: on Android it never reads the system's aliases (Arial is Roboto there), and
// the full name "Roboto" is both the variable Roboto and its static copy, so the Roboto faces name the
// PostScript name only the variable one has.
export interface FallbackFamily {
  readonly font: WebFont;
  readonly regular: readonly string[];
  // From BOLD_FROM, where the family has a bold font of its own.
  readonly bold?: readonly string[];
}

// In the order each web font's stack names them. macOS, Windows and Linux find Arial or one of its
// metric twins (Liberation Sans, Arimo); Android has none of them and finds Roboto, whose weight and
// width axes Chrome sets as it does a web font's (Roboto-Bold is Android 11's own bold). Menlo and
// DejaVu Sans Mono advance 1233/2048 em; Droid Sans Mono (Android's monospace), Courier New and
// Liberation Mono advance 1229/2048.
export const FALLBACKS = {
  "Anybody Fallback": {
    bold: ["Arial Bold", "Arial-BoldMT", "Liberation Sans Bold", "Arimo Bold"],
    font: "Anybody",
    regular: ["Arial", "ArialMT", "Liberation Sans", "Arimo"],
  },
  "Anybody Roboto Fallback": {
    bold: ["Roboto-Bold", "Roboto-Regular"],
    font: "Anybody",
    regular: ["Roboto-Regular"],
  },
  "Martian Mono Fallback": {
    font: "Martian Mono",
    regular: ["Menlo", "DejaVu Sans Mono"],
  },
  "Martian Mono Droid Fallback": {
    font: "Martian Mono",
    regular: [
      "DroidSansMono",
      "Droid Sans Mono",
      "Courier New",
      "Liberation Mono",
    ],
  },
} as const satisfies Record<string, FallbackFamily>;

export type FallbackName = keyof typeof FALLBACKS;

// A width in ch is the "0" of whichever font draws first, so a box sized in ch narrows or widens when
// the web font swaps in for its fallback. The stylesheets size in a web font's own "0" instead, at the
// element's font-stretch and weight: calc(36 * var(--anybody-ch-100-400)), which app/font-fallbacks.css
// defines in em (87_5 for a stretch of 87.5%).
export const CH_LENGTH = /(?<![\w.-])\d*\.?\d+ch\b/gu;

export interface ZeroWidth {
  readonly property: string;
  readonly font: WebFont;
  readonly stretch: number;
  readonly weight: number;
}

const ZERO_PROPERTY =
  /--(?<font>anybody|martian-mono)-ch-(?<stretch>\d+(?:_\d+)?)-(?<weight>\d+)\b/gu;

const zeroWidths = (css: string): ZeroWidth[] =>
  [...css.matchAll(ZERO_PROPERTY)].map((match) => ({
    font: match.groups?.font === "anybody" ? "Anybody" : "Martian Mono",
    property: match[0],
    stretch: Number(match.groups?.stretch.replace("_", ".")),
    weight: Number(match.groups?.weight),
  }));

// Each web font "0" the stylesheets size with, once, in order of its property's name.
export const usedZeroWidths = (css: readonly string[]): ZeroWidth[] =>
  [
    ...new Map(
      zeroWidths(css.join("\n")).map((zero) => [zero.property, zero])
    ).values(),
  ].toSorted((a, b) => a.property.localeCompare(b.property));

// The "0" widths a stylesheet of faces defines, in order.
export const declaredZeroWidths = (css: string): string[] =>
  [...css.matchAll(/(?<property>--[\w-]+-ch-[\w-]+):\s*[\d.]+em;/gu)].map(
    (match) => match.groups?.property ?? ""
  );

const FALLBACK_NAMES = Object.keys(FALLBACKS).filter(
  (name): name is FallbackName => name in FALLBACKS
);

// Each web font's fallbacks, in the order its font stack names them.
export const fallbacksOf = (font: WebFont): FallbackName[] =>
  FALLBACK_NAMES.filter((name) => FALLBACKS[name].font === font);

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
  readonly family: FallbackName;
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
  readonly ratios: readonly Measured[];
  // Each web font's own ascent and descent, in em.
  readonly metrics: Readonly<Record<WebFont, VerticalMetrics>>;
}

// A face to write: its family, local fonts and ranges, and the stretch and weight it is measured at.
export interface FallbackSlot {
  readonly family: FallbackName;
  readonly sources: readonly string[];
  readonly stretch: Span;
  readonly weight: Span;
  readonly at: { readonly stretch: number; readonly weight: number };
}

export const fallbackSlots = (used: UsedFontValues): FallbackSlot[] => {
  const bands = fallbackBands(used);
  const weightSpans = spans(bands.weights, WEIGHT);
  return FALLBACK_NAMES.flatMap((family): FallbackSlot[] => {
    const fallback: FallbackFamily = FALLBACKS[family];
    if (fallback.font === "Martian Mono") {
      return spans(bands.mono, MONO_STRETCH).map((stretch, i) => ({
        at: { stretch: bands.mono[i], weight: 400 },
        family,
        sources: fallback.regular,
        stretch,
        weight: WEIGHT,
      }));
    }
    return spans(bands.sans, SANS_STRETCH).flatMap((stretch, i) =>
      weightSpans.map((weight, j) => ({
        at: { stretch: bands.sans[i], weight: bands.weights[j] },
        family,
        sources:
          bands.weights[j] >= BOLD_FROM && fallback.bold !== undefined
            ? fallback.bold
            : fallback.regular,
        stretch,
        weight,
      }))
    );
  });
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
    const found = measure.ratios.find(
      (m) =>
        m.family === slot.family &&
        m.stretch === slot.at.stretch &&
        m.weight === slot.at.weight
    );
    if (found === undefined) {
      throw new Error(
        `No measurement of ${slot.family} at ${slot.at.stretch}% and weight ${slot.at.weight}`
      );
    }
    const metrics = measure.metrics[FALLBACKS[slot.family].font];
    return {
      ...slot,
      ascent: metrics.ascent / found.ratio,
      descent: metrics.descent / found.ratio,
      sizeAdjust: found.ratio,
    };
  });

// Each @font-face rule of a stylesheet as written or minified: its descriptors, by name, unquoted.
export const fontFaceRules = (css: string): Map<string, string>[] =>
  [...css.matchAll(/@font-face\s*\{(?<body>[^}]*)\}/gu)].map(
    (rule) =>
      new Map(
        (rule.groups?.body ?? "")
          .split(";")
          .map((declaration) => declaration.split(":"))
          .filter((parts) => parts.length >= 2)
          .map(([name, ...value]) => [
            name.trim(),
            value.join(":").trim().replaceAll('"', ""),
          ])
      )
  );

// What a stylesheet's faces declare of what FALLBACKS and the stylesheets decide (family, local
// fonts, stretch and weight), in order: what the test compares with faceText.
export const declaredFaces = (css: string): string[] =>
  fontFaceRules(css).map((rule) => {
    const names = [
      ...(rule.get("src") ?? "").matchAll(/local\((?<name>[^)]+)\)/gu),
    ].map((name) => name.groups?.name);
    return `${rule.get("font-family")}: ${names.join(", ")} at ${rule.get("font-stretch")} / ${rule.get("font-weight")}`;
  });

const spanText = ([low, high]: Span, unit: string): string =>
  low === high ? `${low}${unit}` : `${low}${unit} ${high}${unit}`;

export const rangeText = (face: FallbackSlot): string =>
  `${spanText(face.stretch, "%")} / ${spanText(face.weight, "")}`;

export const faceText = (face: FallbackSlot): string =>
  `${face.family}: ${face.sources.join(", ")} at ${rangeText(face)}`;
