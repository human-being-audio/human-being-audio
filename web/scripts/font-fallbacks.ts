import { readFileSync, writeFileSync } from "node:fs";
import path from "node:path";

import { chromium } from "@playwright/test";

import { PRODUCTS } from "../lib/catalog.ts";
import {
  BOLD_FROM,
  FALLBACK_SOURCES,
  FALLBACK_STYLESHEET,
  fallbackFaces,
  fallbackSlots,
  rangeText,
  readStylesheets,
  usedFontValues,
} from "../lib/font-fallbacks.ts";
import type {
  FallbackFace,
  FontMeasure,
  VerticalMetrics,
} from "../lib/font-fallbacks.ts";

// Writes app/font-fallbacks.css: the local fonts that stand in for Anybody and Martian Mono until
// they arrive, scaled to the widths the web fonts draw at every font-stretch and weight the
// stylesheets use, so text that paints first wraps where it will wrap in the web font and nothing
// moves when the font swaps in. It measures in Chromium against the system's own Arial and Menlo,
// so run it on macOS after a stylesheet takes a new font-stretch or weight:
//
//   npm run fonts:fallbacks

const web = path.resolve(import.meta.dirname, "..");
const out = path.join(web, "app", FALLBACK_STYLESHEET);
const used = usedFontValues(readStylesheets(path.join(web, "app")));
const fontFile = (pkg: string, file: string): string =>
  readFileSync(
    path.join(web, "node_modules/@fontsource-variable", pkg, "files", file)
  ).toString("base64");

// The site's own words, so the widths are measured over its own mix of letters.
const sample = PRODUCTS.flatMap((p) => [p.name, p.kind, p.tagline]).join(" ");

const points = fallbackSlots(used).map((slot) => ({
  mono: slot.family === "Martian Mono Fallback",
  ...slot.at,
}));

const browser = await chromium.launch();
const page = await browser.newPage();

const loadFont = async (
  family: string,
  data: string,
  stretch: string
): Promise<void> => {
  await page.evaluate(
    async (font) => {
      const bytes = Uint8Array.from(
        atob(font.data),
        (c) => c.codePointAt(0) ?? 0
      );
      const face = new FontFace(font.family, bytes, {
        stretch: font.stretch,
        weight: "100 900",
      });
      document.fonts.add(await face.load());
    },
    { data, family, stretch }
  );
};
await loadFont(
  "Anybody",
  fontFile("anybody", "anybody-latin-standard-normal.woff2"),
  "50% 150%"
);
await loadFont(
  "Martian Mono",
  fontFile("martian-mono", "martian-mono-latin-standard-normal.woff2"),
  "75% 112.5%"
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
  ({ at, boldFrom, text }) => {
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
      ...point,
      ratio: point.mono
        ? width('"Martian Mono"', point.stretch, point.weight) /
          width("Menlo", 100, 400)
        : width('"Anybody"', point.stretch, point.weight) /
          width("Arial", 100, point.weight < boldFrom ? 400 : 700),
    }));
  },
  { at: points, boldFrom: BOLD_FROM, text: sample }
);
const measure: FontMeasure = {
  mono: ratios.filter((point) => point.mono),
  monoMetrics: await vertical('"Martian Mono"'),
  sans: ratios.filter((point) => !point.mono),
  sansMetrics: await vertical('"Anybody"'),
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
writeFileSync(
  out,
  `/* Written by scripts/font-fallbacks.ts (npm run fonts:fallbacks): ${Object.keys(FALLBACK_SOURCES).join(" and ")} sized to the web fonts, so nothing moves when they swap in. */\n${faces.map(rule).join("\n")}\n`
);
console.log(`${faces.length} faces → ${path.relative(web, out)}`);
