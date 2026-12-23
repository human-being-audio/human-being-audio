import assert from "node:assert/strict";
import { readFileSync, statSync } from "node:fs";
import { test } from "node:test";

import { PRODUCTS } from "../lib/catalog.ts";
import { lessons } from "../lib/lessons.ts";
import { PRODUCT_MEDIA } from "../lib/media.ts";
import nativeSources from "../lib/native-sources.json" with { type: "json" };
import { buildSitemap } from "../lib/sitemap.ts";
import { lessonPath } from "../lib/structured-data.ts";

void test("four playable lessons link from the correct products and sitemap", () => {
  const listed = new Set(
    buildSitemap([]).map(({ url }) => new URL(url).pathname)
  );
  assert.deepEqual(
    lessons.map((l) => l.slug),
    ["pole-field", "tract-form", "cutline", "lumenverb"]
  );
  for (const { slug, learnHref } of PRODUCTS) {
    const guide = lessons.some((l) => l.slug === slug);
    const path = lessonPath(slug);
    assert.equal(learnHref, guide ? path : undefined, slug);
    assert.equal(listed.has(path), guide, slug);
  }
});
for (const lesson of lessons) {
  const { slug } = lesson;
  void test(`${slug} teaches the audible change, a session and the actual implementation`, () => {
    assert.equal(lesson.takes.length, 3);
    assert.equal(lesson.steps.length, 3);
    const source = nativeSources.lessonEngines[slug];
    assert.equal(source, `products/${slug}/engine/src/engine.cpp`);
    const engine = readFileSync(
      new URL(`../../${source}`, import.meta.url),
      "utf-8"
    ).split("\n");
    assert.equal(engine[lesson.line - 1]?.trim(), lesson.code, slug);
    assert.ok(lesson.prompt.includes("?"), slug);
  });
  void test(`${slug} shows the preset its steps load`, () => {
    const name = /Load (?<name>[A-Z][a-z0-9]*(?: [A-Z][a-z0-9]*)*)/u;
    const preset = name.exec(lesson.steps.join(" "))?.groups?.name ?? "";
    assert.notEqual(preset, "", `${slug}: name a preset to load`);
    const picture = PRODUCT_MEDIA[slug]?.gallery?.[lesson.screenshot];
    const words = `${picture?.label ?? ""} ${picture?.alt ?? ""}`;
    assert.ok(
      words.includes(preset),
      `${slug}: point screenshot at a gallery picture of ${preset}`
    );
  });
  void test(`${slug} includes the real loop comparison, film and timed captions`, () => {
    const folder = new URL(`../public/learn/${slug}/`, import.meta.url);
    for (const id of ["a", "b", "c", "backing", "x", "y", "z"]) {
      const f = readFileSync(new URL(`audio/${id}.flac`, folder));
      assert.equal(f.toString("ascii", 0, 4), "fLaC");
      assert.equal(Math.floor(f.readUIntBE(18, 3) / 16), 48_000);
      assert.equal(f.readUIntBE(21, 5) % 2 ** 36, 268_800);
    }
    for (const [name, limit] of [
      ["film.mp4", 12 * 1024 * 1024],
      ["poster.webp", 400 * 1024],
    ] as const) {
      const { size } = statSync(new URL(name, folder));
      assert.ok(size > 0 && size <= limit, name);
    }
    const text = readFileSync(new URL("film.vtt", folder), "utf-8");
    assert.match(text, /^WEBVTT\s/u);
    assert.equal(text.split("-->").length, 8);
  });
}

void test("the deeper studies match verified engine and test lines and offer a four-bar MIDI part", async () => {
  const { practice } = await import("../lib/practice.ts");
  assert.deepEqual(
    Object.keys(practice).toSorted(),
    lessons.map(({ slug }) => slug).toSorted()
  );
  for (const { slug } of lessons) {
    const study = practice[slug];
    assert.equal(study.settings.length, 3);
    assert.equal(study.reasons.length, 3);
    assert.ok(study.manual.startsWith("page-"));
    for (const [file, line, fragment] of study.sources) {
      const src = readFileSync(
        new URL(`../../${file}`, import.meta.url),
        "utf-8"
      );
      assert.ok(
        src.split("\n")[line - 1]?.includes(fragment),
        `Check ${slug} source at ${file}#L${line}`
      );
    }
    const part = readFileSync(
      new URL(`../public/learn/${slug}/part.mid`, import.meta.url)
    );
    assert.equal(part.toString("ascii", 0, 4), "MThd");
  }
});
