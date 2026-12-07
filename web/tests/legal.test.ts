import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { test } from "node:test";

import { PRODUCT_SLUGS, STUDIO } from "../lib/catalog.ts";
import { UPDATED } from "../lib/legal.ts";
import { PAID_SLUGS } from "../lib/store.ts";

const TEXTS: Record<string, string> = {
  "AGPL-3.0-or-later": "GNU AFFERO GENERAL PUBLIC LICENSE",
  "GPL-3.0-or-later": "GNU GENERAL PUBLIC LICENSE",
};

void test("the terms of sale describe every plug-in's license: the AGPL for every paid one, the GPL at most for free ones", () => {
  for (const slug of PRODUCT_SLUGS) {
    const { license, tier } = STUDIO.products[slug];
    const expectedHeader = TEXTS[license];
    assert.ok(
      expectedHeader !== undefined,
      `${slug} is ${license}: app/terms/page.tsx only describes ${Object.keys(TEXTS).join(" and ")}`
    );
    if (tier === "paid") {
      assert.equal(
        license,
        "AGPL-3.0-or-later",
        `${slug} is paid, and app/terms/page.tsx says every paid plug-in is AGPL`
      );
    }
    const text = readFileSync(
      new URL(`../../products/${slug}/LICENSE`, import.meta.url),
      "utf-8"
    );
    const [firstLine] = text.trim().split("\n");
    assert.equal(
      firstLine?.trim(),
      expectedHeader,
      `products/${slug}/LICENSE is not the ${license} studio.json names`
    );
  }
  assert.ok(PAID_SLUGS.length > 0);
});

void test("each policy page carries a real last-updated date that isn't in the future", () => {
  for (const [page, date] of Object.entries(UPDATED)) {
    assert.match(date, /^\d{4}-\d{2}-\d{2}$/u, page);
    assert.ok(
      new Date(date).getTime() <= Date.now(),
      `${page}'s date ${date} is in the future`
    );
  }
});

const pageText = (page: string): string =>
  readFileSync(new URL(`../app/${page}/page.tsx`, import.meta.url), "utf-8")
    .replaceAll(/\s+/gu, " ")
    .toLowerCase();

void test("the founder's note promises nothing for a year beside terms that give updates for good", () => {
  assert.ok(
    pageText("terms").includes("every update to what you bought, for good"),
    "app/terms/page.tsx no longer promises updates for good: check that the founder's note in app/about/page.tsx still agrees"
  );
  assert.ok(
    !pageText("about").includes("for the year"),
    "app/about/page.tsx: the founder's note says 'for the year' beside terms that give updates for good; only the founder can reword the note"
  );
});
