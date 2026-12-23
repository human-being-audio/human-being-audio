import assert from "node:assert/strict";
import { readdirSync, readFileSync } from "node:fs";
import path from "node:path";
import { test } from "node:test";

import { AUDIO_DEMOS, STEMS } from "../lib/breakbone-paper.ts";
import {
  MAX_DESCRIPTION_LENGTH,
  MAX_TITLE_LENGTH,
  TITLE_SUFFIX,
} from "../lib/metadata.ts";
import { buildSitemap } from "../lib/sitemap.ts";

const web = new URL("../", import.meta.url);
const read = (file: string): string =>
  readFileSync(new URL(file, web), "utf-8");

const sources = (folder: string): string[] =>
  readdirSync(new URL(folder, web), { encoding: "utf-8", recursive: true })
    .map((file) => `${folder}${file.split(path.sep).join("/")}`)
    .filter((file) => /\.tsx?$/u.test(file));

void test("/research/breakbone is unlisted: noindex, absent from sitemap, and unlinked inside the site", () => {
  const paths = buildSitemap([]).map(({ url }) => new URL(url).pathname);
  assert.ok(
    !paths.some((pathname) => pathname.startsWith("/research/breakbone")),
    "/research/breakbone must stay unlisted and out of app/sitemap.ts"
  );

  const pageSource = read("app/research/breakbone/page.tsx");
  assert.match(
    pageSource,
    /robots:\s*\{\s*index:\s*false\s*\}/u,
    "app/research/breakbone/page.tsx must set robots: { index: false }"
  );
  assert.match(
    pageSource,
    /pageMeta\("\/research\/breakbone",\s*null\)/u,
    "app/research/breakbone/page.tsx must spread pageMeta('/research/breakbone', null)"
  );

  const allowed = new Set([
    "app/research/breakbone/page.tsx",
    "lib/breakbone-paper.ts",
  ]);
  const linkPattern = /["'`]\/research\/breakbone(?=[#"'`/?]|$)/mu;
  for (const file of [...sources("app/"), ...sources("lib/")]) {
    if (allowed.has(file)) {
      continue;
    }
    assert.doesNotMatch(
      read(file),
      linkPattern,
      `${file} links to /research/breakbone: the page must only be linked from Breakbone GitHub READMEs`
    );
  }
});

void test("/research/breakbone metadata stays within title and description budgets", () => {
  const pageSource = read("app/research/breakbone/page.tsx");
  const titleMatch = /\btitle:\s*"(?<title>[^"]+)"/u.exec(pageSource);
  const descMatch = /\bdescription:\s*\n?\s*"(?<desc>[^"]+)"/u.exec(pageSource);
  const title = titleMatch?.groups?.title ?? "";
  const description = descMatch?.groups?.desc ?? "";
  const renderedTitle = `${title}${TITLE_SUFFIX}`;

  assert.ok(
    renderedTitle.length > 0 && renderedTitle.length <= MAX_TITLE_LENGTH,
    `Title "${renderedTitle}" is ${renderedTitle.length} chars (max ${MAX_TITLE_LENGTH})`
  );
  assert.ok(
    description.length > 0 && description.length <= MAX_DESCRIPTION_LENGTH,
    `Description is ${description.length} chars (max ${MAX_DESCRIPTION_LENGTH})`
  );
});

void test("every Breakbone research audio demo resolves to a valid lossless FLAC file under public/", () => {
  const urls = new Set<string>();
  for (const demo of AUDIO_DEMOS) {
    urls.add(demo.mixSrc);
    if (demo.kind === "mixer") {
      for (const stem of STEMS) {
        urls.add(demo.stems[stem.key]);
      }
      for (const tx of demo.transforms) {
        urls.add(tx.src);
      }
    } else {
      for (const stem of STEMS) {
        urls.add(demo.refStems[stem.key]);
        urls.add(demo.estStems[stem.key]);
      }
    }
  }

  assert.equal(STEMS.length, 8, `Expected 8 native stems, got ${STEMS.length}`);
  assert.ok(
    urls.size >= 60,
    `Expected at least 60 audio files, got ${urls.size}`
  );
  const lengths = new Map<string, Set<number>>();
  for (const url of urls) {
    assert.ok(
      url.startsWith("/research/breakbone/audio/") && url.endsWith(".flac"),
      `Unexpected audio path: ${url}`
    );
    const bytes = readFileSync(new URL(`public${url}`, web));
    assert.equal(
      bytes.subarray(0, 4).toString("ascii"),
      "fLaC",
      `${url} is not a valid FLAC file`
    );
    const demo = path.posix.dirname(url);
    lengths.set(
      demo,
      (lengths.get(demo) ?? new Set()).add(bytes.readUIntBE(21, 5) % 2 ** 36)
    );
  }
  for (const [demo, frames] of lengths) {
    assert.equal(
      frames.size,
      1,
      `${demo} has files of different lengths, and one that joins the loop late would drift from the rest`
    );
  }
});
