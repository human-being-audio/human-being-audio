import assert from "node:assert/strict";
import { readFileSync, statSync } from "node:fs";
import { test } from "node:test";

import { locations, stems } from "../lib/arrangement.ts";
import { course, LISTED_COURSE } from "../lib/blind-corner.ts";
import { buildSitemap } from "../lib/sitemap.ts";

const root = new URL("../public/learn/blind-corner/", import.meta.url);
const audio = (name: string) => {
  const clip = readFileSync(new URL(name, root));
  assert.equal(clip.toString("ascii", 0, 4), "fLaC");
  assert.equal(Math.floor(clip.readUIntBE(18, 3) / 16), 48_000);
  assert.equal(clip.readUIntBE(21, 5) % 2 ** 36, 537_600);
};

void test("four advanced chapters follow one 128-bar arrangement", () => {
  assert.deepEqual(
    course.map(({ id }) => id),
    ["05", "06", "07", "08"]
  );
  const pages = new Set(
    buildSitemap([]).map((item) => new URL(item.url).pathname)
  );
  assert.deepEqual(
    locations.map(([bar]) => bar),
    [1, 17, 25, 33, 49, 65, 81, 89, 105, 113]
  );
  for (const chapter of course) {
    assert.equal(
      pages.has(`/learn/blind-corner/${chapter.slug}`),
      LISTED_COURSE.includes(chapter),
      `the sitemap lists /learn/blind-corner/${chapter.slug} exactly when the site shows the course`
    );
    const [file, line, text] = chapter.source;
    assert.ok(
      readFileSync(new URL(`../../${file}`, import.meta.url), "utf-8")
        .split("\n")
        .at(line - 1)
        ?.includes(text) === true,
      `Refresh the ${chapter.slug} source link`
    );
    assert.equal(file.split("/")[1], chapter.products[0]);
    assert.equal(chapter.options.length, 3);
    assert.ok(chapter.steps.length >= 4);
    assert.notEqual(chapter.pair[0], chapter.pair[1]);
  }
});
void test("the session, eight aligned stems, twelve mixes and four narrated videos ship together", () => {
  assert.equal(stems.length, 8);
  for (const [slug] of stems) {
    audio(`stems/${slug}.flac`);
  }
  for (const { id } of course) {
    for (const take of ["x", "y", "z"]) {
      audio(`${id}/${take}.flac`);
      if (id !== "08") {
        audio(`${id}/solo-${take}.flac`);
      }
    }
    const length = statSync(new URL(`${id}/film.mp4`, root)).size;
    assert.ok(length > 1_000_000 && length < 16 * 1024 * 1024);
    const vtt = readFileSync(new URL(`${id}/film.vtt`, root), "utf-8");
    assert.equal(vtt.split("-->").length, 11);
    assert.ok(statSync(new URL(`${id}/poster.webp`, root)).size > 1000);
  }
  assert.equal(
    readFileSync(new URL("drop.zip", root)).toString("ascii", 0, 2),
    "PK"
  );
  assert.equal(
    readFileSync(new URL("session.zip", root)).toString("ascii", 0, 2),
    "PK"
  );
  assert.ok(statSync(new URL("blind-corner.m4a", root)).size > 2_000_000);
});
