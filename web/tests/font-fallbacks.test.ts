import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import path from "node:path";
import { test } from "node:test";

import {
  FALLBACK_STYLESHEET,
  declaredRanges,
  fallbackSlots,
  rangeText,
  readStylesheets,
  usedFontValues,
} from "../lib/font-fallbacks.ts";

const app = path.resolve(import.meta.dirname, "../app");
const read = (file: string): string =>
  readFileSync(path.join(app, file), "utf-8");

void test("the font fallbacks have a face for every font-stretch and weight the stylesheets use", () => {
  assert.deepEqual(
    declaredRanges(read(FALLBACK_STYLESHEET)),
    fallbackSlots(usedFontValues(readStylesheets(app))).map(rangeText),
    `app/${FALLBACK_STYLESHEET} was written for other font-stretch or font-weight values than the stylesheets now use, so text set in a new one would move when the web font swaps in. Run npm run fonts:fallbacks in web/ on macOS and commit the file it writes.`
  );
});

void test("each font stack names its fallback right after the web font", () => {
  const globals = read("globals.css");
  for (const [variable, font] of [
    ["--font-sans", "Anybody"],
    ["--font-mono", "Martian Mono"],
  ]) {
    const stack = new RegExp(
      `${variable}:\\s*"${font}",\\s*"${font} Fallback",`,
      "u"
    );
    assert.match(
      globals,
      stack,
      `${variable} in app/globals.css must start "${font}", "${font} Fallback": the fallback (app/${FALLBACK_STYLESHEET}) is sized to ${font}, and only holds the text where ${font} will put it if it is the font drawn until ${font} arrives.`
    );
  }
});

void test("usedFontValues reads stretches and weights, shorthand weights included", () => {
  const used = usedFontValues([
    ".a { font-stretch: 112%; font-weight: 650; }",
    ".b { font: 450 var(--step--2)/1.4 var(--font-mono); font-stretch: 87.5%; }",
  ]);
  assert.deepEqual(used.stretches, [87.5, 112]);
  assert.deepEqual(used.weights, [400, 450, 650, 700]);
});

void test("fallback faces cover the whole of each axis, meeting halfway between measured values", () => {
  const slots = fallbackSlots({ stretches: [100, 120], weights: [400, 700] });
  assert.deepEqual(slots.map(rangeText), [
    "50% 110% / 1 550",
    "50% 110% / 550 1000",
    "110% 150% / 1 550",
    "110% 150% / 550 1000",
    "75% 112.5% / 1 1000",
  ]);
  assert.deepEqual(
    slots.map((slot) => slot.sources[0]),
    ["Arial", "Arial Bold", "Arial", "Arial Bold", "Menlo"]
  );
});
