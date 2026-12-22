import assert from "node:assert/strict";
import { readdirSync, readFileSync } from "node:fs";
import { test } from "node:test";

import { PRODUCTS_BY_SLUG } from "../lib/catalog.ts";
import afterbar from "../lib/manuals/afterbar.ts";

const product = new URL("../../products/afterbar/", import.meta.url);
const read = (url: URL): string => readFileSync(url, "utf-8");

const manual = [
  afterbar.intro,
  afterbar.quickStart,
  afterbar.layout,
  ...afterbar.examples.flatMap(({ title, setup, steps, listen }) => [
    [title, setup, listen],
    steps,
  ]),
  ...afterbar.pages.map(({ title, body }) => [title, ...body]),
  Object.values(afterbar.parameters),
].flat();
const { tagline, body, features, credits } = PRODUCTS_BY_SLUG.afterbar;
const card = [tagline, body, credits, ...features.flat()];
const privacy =
  /<h3>Afterbar[\s\S]*?<\/p>/u
    .exec(read(new URL("../app/privacy/page.tsx", import.meta.url)))?.[0]
    .replaceAll(/\s+/gu, " ") ?? "";

// The words an Afterbar control shows, as the source spells them: a caption that ends in a part or a take is
// written up to that name.
const CONTROLS = [
  "Clip",
  "Chain",
  "Mix",
  "Song",
  "Loop",
  "Drag MIDI",
  "No arpeggio",
  "Follow ",
  "Up",
  "Bounce",
  "Continue",
  "Continue from ",
  "Another after ",
  "all parts",
  "What the model gets",
  "Recover take",
  "Record audio",
  "Record MIDI",
  "Play phrase",
  "Set up transcription",
  "Identify parts",
  "Analyse audio",
  "Use this part",
  "Use layout",
  "Split mix",
  "Transcribe",
  "Vary",
  "Pick bars",
  "Play loop",
  "Save take",
  "Print sound",
  "Arm audio print",
  "Hear print",
  "Local only",
  "Last bar",
  "Full print",
  "Sound map",
  " print on",
  "Bridge",
  "New part",
  "Replace",
  "MIDI out",
  "Custom keys",
] as const;
const RETRY = "Retry once if no take is usable";

void test("the site's Afterbar text uses no name the plug-in has retired", () => {
  const rows = [
    ...read(new URL("tests/WordsTests.cpp", product)).matchAll(
      /^ {4}\{R"\((?<pattern>.*)\)", "(?<instead>.*)"\},$/gmu
    ),
  ];
  assert.ok(rows.length > 6, "Read the retired names in WordsTests.cpp");
  assert.ok(privacy.length > 0, "Find Afterbar's section of the privacy page");
  for (const { groups } of rows) {
    const { pattern = "", instead = "" } = groups ?? {};
    // As in WordsTests.cpp: capital OUT is the old control, and "out" is a word.
    const word = new RegExp(pattern, pattern.includes("OUT") ? "u" : "iu");
    for (const text of [...manual, ...card, privacy]) {
      assert.ok(
        !word.test(text),
        `The site says "${text}". Say ${instead} instead.`
      );
    }
  }
});

void test("every Afterbar control the site names is in the plug-in under that name", () => {
  const source = readdirSync(product)
    .filter((file) => /\.(?:h|cpp)$/u.test(file))
    .map((file) => read(new URL(file, product)))
    .join("\n");
  const prose = manual.join("\n");
  for (const label of [...CONTROLS, RETRY]) {
    assert.ok(
      source.includes(`"${label}"`) || source.includes(`"${label}…"`),
      `No control in products/afterbar reads "${label}". Give the manual its name today, and list that here`
    );
    assert.ok(
      (label === RETRY ? privacy : prose).includes(label.trim()),
      `The site no longer names "${label}". Take it off this list`
    );
  }
});
