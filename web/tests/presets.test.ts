import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { test } from "node:test";

import { PRODUCT_SLUGS } from "../lib/catalog.ts";
import { PICKER_GUIDE } from "../lib/guide.ts";

void test("the 'which one should I get' guide covers every plug-in across plain-English use cases", () => {
  assert.ok(PICKER_GUIDE.length >= 5);
  const covered = new Set<string>();
  for (const group of PICKER_GUIDE) {
    assert.ok(group.title.length > 0);
    assert.ok(group.summary.length > 0);
    assert.ok(group.picks.length > 0);
    for (const pick of group.picks) {
      assert.ok(
        pick.why.length > 0,
        `${pick.slug} missing plain-English summary`
      );
      covered.add(pick.slug);
    }
  }
  for (const slug of PRODUCT_SLUGS) {
    assert.ok(covered.has(slug), `${slug} is missing from PICKER_GUIDE`);
  }
});

void test("plug-in pages render FACTORY_PRESETS and the home page renders PICKER_GUIDE", () => {
  const app = new URL("../app/", import.meta.url);
  assert.match(
    readFileSync(new URL("plugins/[slug]/page.tsx", app), "utf-8"),
    /FACTORY_PRESETS\[slug\]/u
  );
  assert.match(
    readFileSync(new URL("page.tsx", app), "utf-8"),
    /PICKER_GUIDE/u
  );
});
