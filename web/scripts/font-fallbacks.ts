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
import type { FallbackFace, FontMeasure } from "../lib/font-fallbacks.ts";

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
const measure: FontMeasure = await page.evaluate(
  async ({ anybody, boldFrom, martian, text, at }) => {
    const load = async (family: string, data: string, stretch: string) => {
      const bytes = Uint8Array.from(atob(data), (c) => c.codePointAt(0) ?? 0);
      const face = new FontFace(family, bytes, { stretch, weight: "100 900" });
      document.fonts.add(await face.load());
    };
    await load("Anybody", anybody, "50% 150%");
    await load("Martian Mono", martian, "75% 112.5%");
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
    const vertical = (family: string) => {
      const context = document.createElement("canvas").getContext("2d");
      if (context === null) {
        throw new Error("No 2D canvas to measure fonts with");
      }
      context.font = `1000px ${family}`;
      const metrics = context.measureText("Hxg");
      return {
        ascent: metrics.fontBoundingBoxAscent / 1000,
        descent: metrics.fontBoundingBoxDescent / 1000,
      };
    };
    const ratio = ({ mono, stretch, weight }: (typeof at)[number]) =>
      mono
        ? width('"Martian Mono"', stretch, weight) / width("Menlo", 100, 400)
        : width('"Anybody"', stretch, weight) /
          width("Arial", 100, weight < boldFrom ? 400 : 700);
    return {
      mono: at.filter((p) => p.mono).map((p) => ({ ...p, ratio: ratio(p) })),
      monoMetrics: vertical('"Martian Mono"'),
      sans: at.filter((p) => !p.mono).map((p) => ({ ...p, ratio: ratio(p) })),
      sansMetrics: vertical('"Anybody"'),
    };
  },
  {
    anybody: fontFile("anybody", "anybody-latin-standard-normal.woff2"),
    at: points,
    boldFrom: BOLD_FROM,
    martian: fontFile("martian-mono", "martian-mono-latin-standard-normal.woff2"),
    text: sample,
  }
);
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
