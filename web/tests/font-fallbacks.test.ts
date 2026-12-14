import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import path from "node:path";
import { test } from "node:test";

import {
  CH_LENGTH,
  FALLBACK_STYLESHEET,
  declaredFaces,
  declaredZeroWidths,
  faceText,
  fallbackSlots,
  fallbacksOf,
  readStylesheets,
  stylesheetFiles,
  usedFontValues,
  usedZeroWidths,
} from "../lib/font-fallbacks.ts";

const app = path.resolve(import.meta.dirname, "../app");
const read = (file: string): string =>
  readFileSync(path.join(app, file), "utf-8");

void test("the font fallbacks have a face for every family, font-stretch and weight they stand in for", () => {
  assert.deepEqual(
    declaredFaces(read(FALLBACK_STYLESHEET)),
    fallbackSlots(usedFontValues(readStylesheets(app))).map(faceText),
    `app/${FALLBACK_STYLESHEET} was written for other fallback families, local fonts, font-stretch or font-weight values than lib/font-fallbacks.ts and the stylesheets now give, so text set in a new one would move when the web font swaps in. Run npm run fonts:fallbacks in web/ on macOS and commit the file it writes.`
  );
});

void test("the stylesheets size nothing in ch", () => {
  for (const file of stylesheetFiles(app)) {
    const css = readFileSync(file, "utf-8").replaceAll(
      /\/\*[\s\S]*?\*\//gu,
      ""
    );
    assert.deepEqual(
      css.match(CH_LENGTH) ?? [],
      [],
      `${path.relative(app, file)} sizes in ch, the "0" of whichever font draws first, so the box changes width when the web font swaps in for its fallback. Use em at the web font's own "0" width, at the element's own font-stretch and weight: calc(36 * var(--anybody-ch-100-400)), or var(--martian-mono-ch-87_5-420) for Martian Mono (87_5 is a stretch of 87.5%). Then run npm run fonts:fallbacks in web/ on macOS, which writes the width into app/${FALLBACK_STYLESHEET}.`
    );
  }
});

void test("the font fallbacks define every web font zero width the stylesheets size with", () => {
  assert.deepEqual(
    declaredZeroWidths(read(FALLBACK_STYLESHEET)),
    usedZeroWidths(readStylesheets(app)).map((zero) => zero.property),
    `app/${FALLBACK_STYLESHEET} defines other "0" widths than the stylesheets use, so a width in an undefined one is ignored. Run npm run fonts:fallbacks in web/ on macOS and commit the file it writes.`
  );
});

void test("each font stack names its fallbacks right after the web font, in their order", () => {
  const globals = read("globals.css");
  for (const [variable, font] of [
    ["--font-sans", "Anybody"],
    ["--font-mono", "Martian Mono"],
  ] as const) {
    const names = [font, ...fallbacksOf(font)];
    const stack = new RegExp(`${variable}:(?<stack>[^;]+);`, "u")
      .exec(globals)
      ?.groups?.stack.split(",")
      .map((name) => name.trim().replaceAll('"', ""));
    assert.deepEqual(
      stack?.slice(0, names.length),
      names,
      `${variable} in app/globals.css must start ${names.map((name) => `"${name}"`).join(", ")}: each fallback (app/${FALLBACK_STYLESHEET}) is sized to ${font}, and only holds the text where ${font} will put it if it is the font drawn until ${font} arrives.`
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
  assert.deepEqual(slots.map(faceText), [
    "Anybody Fallback: Arial, ArialMT, Liberation Sans, Arimo at 50% 110% / 1 550",
    "Anybody Fallback: Arial Bold, Arial-BoldMT, Liberation Sans Bold, Arimo Bold at 50% 110% / 550 1000",
    "Anybody Fallback: Arial, ArialMT, Liberation Sans, Arimo at 110% 150% / 1 550",
    "Anybody Fallback: Arial Bold, Arial-BoldMT, Liberation Sans Bold, Arimo Bold at 110% 150% / 550 1000",
    "Anybody Roboto Fallback: Roboto-Regular at 50% 110% / 1 550",
    "Anybody Roboto Fallback: Roboto-Bold, Roboto-Regular at 50% 110% / 550 1000",
    "Anybody Roboto Fallback: Roboto-Regular at 110% 150% / 1 550",
    "Anybody Roboto Fallback: Roboto-Bold, Roboto-Regular at 110% 150% / 550 1000",
    "Martian Mono Fallback: Menlo, DejaVu Sans Mono at 75% 112.5% / 1 1000",
    "Martian Mono Droid Fallback: DroidSansMono, Droid Sans Mono, Courier New, Liberation Mono at 75% 112.5% / 1 1000",
  ]);
});

void test("usedZeroWidths reads each web font zero once, its stretch and weight from its name", () => {
  assert.deepEqual(
    usedZeroWidths([
      ".a { max-inline-size: calc(36 * var(--anybody-ch-100-400)); }",
      ".b { grid-template-columns: calc(9 * var(--martian-mono-ch-87_5-420)) 1fr; }",
      ".c { max-inline-size: calc(60 * var(--anybody-ch-100-400)); }",
    ]),
    [
      {
        font: "Anybody",
        property: "--anybody-ch-100-400",
        stretch: 100,
        weight: 400,
      },
      {
        font: "Martian Mono",
        property: "--martian-mono-ch-87_5-420",
        stretch: 87.5,
        weight: 420,
      },
    ]
  );
  assert.deepEqual(
    "max-inline-size: 36ch; inline-size: 4.5ch; --anybody-ch-100-400".match(
      CH_LENGTH
    ),
    ["36ch", "4.5ch"]
  );
});

void test("declaredFaces reads a face as written or as minified", () => {
  const written = `@font-face {
  font-family: "Anybody Fallback";
  src:
    local("Arial"), local("ArialMT");
  font-stretch: 50% 86.25%;
  font-weight: 1 325;
  size-adjust: 80.47%;
}`;
  const minified =
    "@font-face{font-family:Anybody Fallback;src:local(Arial),local(ArialMT);font-stretch:50% 86.25%;font-weight:1 325;size-adjust:80.47%}";
  const face = "Anybody Fallback: Arial, ArialMT at 50% 86.25% / 1 325";
  assert.deepEqual(declaredFaces(written), [face]);
  assert.deepEqual(declaredFaces(minified), [face]);
});
