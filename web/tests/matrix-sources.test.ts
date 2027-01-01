import assert from "node:assert/strict";
import { globSync, readFileSync } from "node:fs";
import { test } from "node:test";
import { fileURLToPath } from "node:url";

import { PRODUCTS_BY_SLUG } from "../lib/catalog.ts";
import type { ProductManual } from "../lib/manuals.ts";
import { MANUALS } from "../lib/manuals.ts";

const repo = fileURLToPath(new URL("../..", import.meta.url));

// Manuals of plug-ins with a matrix that never list its sources.
const NO_LIST = [
  "hatflux",
  "hba-3x12",
  "isotidal",
  "kindred",
  "tract-form",
  "varactor",
];

// The matrix sources a plug-in's menus name, from the table its engine reads. "Off" comes first and is none.
const matrixSources = (slug: string): string[] => {
  const files = globSync(
    [
      `products/${slug}/core/include/*/modulation.h`,
      `products/${slug}/core/src/params.cpp`,
    ],
    { cwd: repo }
  );
  for (const file of files.toSorted()) {
    const table = /\bkModSource(?:s|Names)\{(?<rows>[\s\S]*?)\};/u.exec(
      readFileSync(`${repo}/${file}`, "utf-8")
    )?.groups?.rows;
    if (table === undefined) {
      continue;
    }
    const named = table.includes('{"')
      ? /\{"(?<name>[^"]+)"/gu
      : /"(?<name>[^"]+)"/gu;
    const [off, ...sources] = [...table.matchAll(named)].map(
      ({ groups }) => groups?.name ?? ""
    );
    assert.equal(off, "Off", `${file}: its source table starts with Off`);
    return sources;
  }
  return [];
};

// What a manual may call a source besides the name in the menus.
const ALSO: Record<string, readonly string[]> = {
  "Amp Env": ["amp and filter envelopes"],
  Bend: ["pitch bend"],
  Env: ["mod env"],
  "Flt Env": ["filter env", "amp and filter envelopes"],
  "Func 1": ["F1"],
  "Func 2": ["F2"],
  "LFO 1": ["L1"],
  "LFO 2": ["L2"],
  "LFO 3": ["L3"],
  "LFO 4": ["L4"],
  "Motion 1": ["Mod 1"],
  "Motion 2": ["Mod 2"],
  Pressure: ["aftertouch"],
  Slide: ["MPE Slide"],
  "Voice Rnd": ["voice random"],
  Wheel: ["mod wheel"],
};
const spoken = (source: string): string[] =>
  [source, ...(ALSO[source] ?? [])].map((name) => name.toLowerCase());

const numbered = (name: string, from: number, to: number): string =>
  Array.from({ length: to - from + 1 }, (_, i) => `${name}${from + i}`).join(
    ", "
  );
const COUNTS = ["none", "one", "two", "three", "four", "five", "six"];

// The sentence that lists the matrix's sources, with its asides gone and its ranges and counts written out.
const sourceList = (
  slug: string,
  manual: ProductManual
): string | undefined => {
  const lists = manual.pages
    .flatMap(({ body }) => body)
    .filter((paragraph) => /matrix/iu.test(paragraph))
    .flatMap((paragraph) => [
      ...paragraph.matchAll(
        /(?:ources are|matrix routes|matrix connects|Alongside) (?<list>.+?)(?: to any |; its destinations|\.(?: |$)| source \()/gu
      ),
    ])
    .map(({ groups }) => groups?.list ?? "");
  assert.ok(lists.length < 2, `${slug} lists its matrix sources twice`);
  return lists[0]
    ?.replaceAll(/ \([^)]*\)/gu, "")
    .replaceAll(
      /, (?:each|the|how) [^;]*(?=;)/gu,
      (aside, _at, whole: string) =>
        whole.indexOf(";") < whole.lastIndexOf(";") ? "" : aside
    )
    .replaceAll(
      /\b(?<name>[A-Z][a-z]* ?)(?<from>\d)(?:–| to \k<name>?)(?<to>\d)/gu,
      (_, name: string, from: string, to: string) =>
        numbered(name, Number(from), Number(to))
    )
    .replaceAll(/\b(?<count>\w+) modulators/gu, (_, count: string) =>
      numbered("Mod ", 1, COUNTS.indexOf(count))
    )
    .replaceAll("eight macros", numbered("Macro ", 1, 8));
};

const slugs = Object.keys(MANUALS);
const everyName = [
  ...new Set(slugs.flatMap(matrixSources).flatMap(spoken)),
].toSorted((a, b) => b.length - a.length);
const anyName = new RegExp(`(?<!\\w)(?:${everyName.join("|")})(?!\\w)`, "giu");

void test("a manual that lists the matrix's sources lists the ones the plug-in has", () => {
  const unlisted: string[] = [];
  const wrong: Record<string, { missing: string[]; notThere: string[] }> = {};
  for (const [slug, manual] of Object.entries(MANUALS)) {
    const sources = matrixSources(slug);
    const list = sourceList(slug, manual);
    if (list === undefined) {
      if (sources.length > 0) {
        unlisted.push(slug);
      }
      continue;
    }
    const names = new Set(
      [...list.matchAll(anyName)].map(([name]) => name.toLowerCase())
    );
    const missing = sources.filter(
      (source) => !spoken(source).some((name) => names.has(name))
    );
    const own = new Set(sources.flatMap(spoken));
    const notThere = [...names].filter((name) => !own.has(name));
    if (missing.length > 0 || notThere.length > 0) {
      wrong[slug] = { missing, notThere };
    }
  }
  assert.deepEqual(
    wrong,
    {},
    "in lib/manuals/, list the sources of the plug-in's own table (kModSources)"
  );
  assert.deepEqual(unlisted.toSorted(), NO_LIST);
});

void test("a product's copy counts the matrix sources it has", () => {
  const counts = Object.values(PRODUCTS_BY_SLUG).flatMap(({ slug, features }) =>
    [
      ...features
        .flat()
        .join(" ")
        .matchAll(/\bpatch (?<count>\d+) (?:modulation )?sources/giu),
    ].map(({ groups }) => [slug, Number(groups?.count)] as const)
  );
  assert.ok(counts.length > 0);
  assert.deepEqual(
    counts,
    counts.map(([slug]) => [slug, matrixSources(slug).length] as const),
    "lib/catalog.ts: count the sources of the plug-in's own table (kModSources)"
  );
});
