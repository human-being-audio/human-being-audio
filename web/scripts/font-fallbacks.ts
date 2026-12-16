import { readFileSync, writeFileSync } from "node:fs";
import path from "node:path";

import { chromium } from "@playwright/test";

import { RELEASED_PRODUCTS } from "../lib/catalog.ts";
import {
  BOLD_FROM,
  FALLBACKS,
  FALLBACK_STYLESHEET,
  fallbackFaces,
  fallbackSlots,
  rangeText,
  readStylesheets,
  usedFontValues,
  usedZeroWidths,
} from "../lib/font-fallbacks.ts";
import type {
  FallbackFace,
  FallbackName,
  FontMeasure,
  VerticalMetrics,
} from "../lib/font-fallbacks.ts";

// Writes app/font-fallbacks.css: the local fonts that stand in for Anybody and Martian Mono until
// they arrive, scaled to the widths the web fonts draw at every font-stretch and weight the
// stylesheets use, so text that paints first wraps where it will wrap in the web font and nothing
// moves when the font swaps in. It measures in Chromium against the system's own Arial, Menlo and
// Courier New, so run it on macOS after a stylesheet takes a new font-stretch or weight:
//
//   npm run fonts:fallbacks

const web = path.resolve(import.meta.dirname, "..");
const out = path.join(web, "app", FALLBACK_STYLESHEET);
const stylesheets = readStylesheets(path.join(web, "app"));
const used = usedFontValues(stylesheets);
const zeros = usedZeroWidths(stylesheets);
const fontFile = (pkg: string, file: string): string =>
  readFileSync(
    path.join(web, "node_modules/@fontsource-variable", pkg, "files", file)
  ).toString("base64");

// The site's own words, so the widths are measured over its own mix of letters.
const sample = RELEASED_PRODUCTS.flatMap((p) => [
  p.name,
  p.kind,
  p.tagline,
]).join(" ");

interface Drawn {
  readonly family: string;
  readonly stretch: number;
  readonly weight: number;
}

// Each family's local font as it is drawn where it stands in, which its faces are measured against.
// Arial, Menlo and Courier New (Droid Sans Mono's advance, which macOS lacks) as macOS has them;
// Roboto from @fontsource-variable/roboto, at the weight and width asked for, as Chrome sets a local()
// variable font's axes on Android.
const drawn: Record<
  FallbackName,
  (at: { stretch: number; weight: number }) => Drawn
> = {
  "Anybody Fallback": (at) => ({
    family: "Arial",
    stretch: 100,
    weight: at.weight < BOLD_FROM ? 400 : 700,
  }),
  "Anybody Roboto Fallback": (at) => ({
    family: '"Roboto"',
    stretch: at.stretch,
    weight: at.weight,
  }),
  "Martian Mono Droid Fallback": () => ({
    family: '"Courier New"',
    stretch: 100,
    weight: 400,
  }),
  "Martian Mono Fallback": () => ({
    family: "Menlo",
    stretch: 100,
    weight: 400,
  }),
};

const points = fallbackSlots(used).map((slot) => ({
  at: slot.at,
  drawn: drawn[slot.family](slot.at),
  family: slot.family,
  font: `"${FALLBACKS[slot.family].font}"`,
}));

const browser = await chromium.launch();
const page = await browser.newPage();

const loadFont = async (
  family: string,
  data: string,
  axes: { stretch: string; weight: string }
): Promise<void> => {
  await page.evaluate(
    async (font) => {
      const bytes = Uint8Array.from(
        atob(font.data),
        (c) => c.codePointAt(0) ?? 0
      );
      const face = new FontFace(font.family, bytes, font.axes);
      document.fonts.add(await face.load());
    },
    { axes, data, family }
  );
};
await loadFont(
  "Anybody",
  fontFile("anybody", "anybody-latin-standard-normal.woff2"),
  { stretch: "50% 150%", weight: "100 900" }
);
await loadFont(
  "Martian Mono",
  fontFile("martian-mono", "martian-mono-latin-standard-normal.woff2"),
  { stretch: "75% 112.5%", weight: "100 800" }
);
await loadFont(
  "Roboto",
  fontFile("roboto", "roboto-latin-standard-normal.woff2"),
  { stretch: "75% 100%", weight: "100 900" }
);

// A font's ascent and descent, in em.
const vertical = async (family: string): Promise<VerticalMetrics> =>
  await page.evaluate((name) => {
    const context = document.createElement("canvas").getContext("2d");
    if (context === null) {
      throw new Error("No 2D canvas to measure fonts with");
    }
    context.font = `1000px ${name}`;
    const metrics = context.measureText("Hxg");
    return {
      ascent: metrics.fontBoundingBoxAscent / 1000,
      descent: metrics.fontBoundingBoxDescent / 1000,
    };
  }, family);

// Each point's width in the web font over its width in the local font that stands in for it.
const ratios = await page.evaluate(
  ({ at, text }) => {
    const box = document.createElement("span");
    box.style.cssText =
      "position:absolute;white-space:nowrap;font-size:100px;line-height:1";
    box.textContent = text;
    document.body.append(box);
    const width = (family: string, stretch: number, weight: number) => {
      box.style.fontFamily = family;
      box.style.fontStretch = `${stretch}%`;
      box.style.fontWeight = String(weight);
      return box.getBoundingClientRect().width;
    };
    return at.map((point) => ({
      family: point.family,
      ratio:
        width(point.font, point.at.stretch, point.at.weight) /
        width(point.drawn.family, point.drawn.stretch, point.drawn.weight),
      stretch: point.at.stretch,
      weight: point.at.weight,
    }));
  },
  { at: points, text: sample }
);
// Each "0" the stylesheets size with, as the browser takes ch at that stretch and weight, in em.
const zeroWidths = await page.evaluate(
  (at) => {
    const box = document.createElement("span");
    box.style.cssText =
      "position:absolute;display:block;font-size:100px;inline-size:100ch";
    document.body.append(box);
    return at.map((zero) => {
      box.style.fontFamily = `"${zero.font}"`;
      box.style.fontStretch = `${zero.stretch}%`;
      box.style.fontWeight = String(zero.weight);
      return box.getBoundingClientRect().width / 100 / 100;
    });
  },
  [...zeros]
);
const measure: FontMeasure = {
  metrics: {
    Anybody: await vertical('"Anybody"'),
    "Martian Mono": await vertical('"Martian Mono"'),
  },
  ratios,
};
await browser.close();

const percent = (value: number): string => `${(value * 100).toFixed(2)}%`;
const rule = (face: FallbackFace): string => {
  const [stretch, weight] = rangeText(face).split(" / ");
  return [
    "@font-face {",
    `  font-family: "${face.family}";`,
    `  src: ${face.sources.map((name) => `local("${name}")`).join(", ")};`,
    `  font-stretch: ${stretch};`,
    `  font-weight: ${weight};`,
    `  size-adjust: ${percent(face.sizeAdjust)};`,
    `  ascent-override: ${percent(face.ascent)};`,
    `  descent-override: ${percent(face.descent)};`,
    "  line-gap-override: 0%;",
    "}",
  ].join("\n");
};

const faces = fallbackFaces(measure, used);
const root = [
  ":root {",
  ...zeros.map(
    (zero, i) => `  ${zero.property}: ${zeroWidths[i].toFixed(4)}em;`
  ),
  "}",
];
writeFileSync(
  out,
  `/* Written by scripts/font-fallbacks.ts (npm run fonts:fallbacks): ${new Intl.ListFormat("en").format(Object.keys(FALLBACKS))} sized to the web fonts, so nothing moves when they swap in, and the web fonts' own "0" (ch) at each stretch and weight the stylesheets size with. */\n${[...root, ...faces.map(rule)].join("\n")}\n`
);
console.log(
  `${faces.length} faces and ${zeros.length} "0" widths → ${path.relative(web, out)}`
);
