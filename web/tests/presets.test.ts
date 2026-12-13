import assert from "node:assert/strict";
import { readdirSync, readFileSync } from "node:fs";
import path from "node:path";
import { test } from "node:test";

import { isComposer, PRODUCT_SLUGS } from "../lib/catalog.ts";
import { PICKER_GUIDE } from "../lib/guide.ts";
import { FACTORY_PRESETS } from "../lib/presets.ts";

const sortNames = (left: string, right: string): number =>
  left.localeCompare(right, "en", { numeric: true, sensitivity: "base" });

const isRecord = (value: unknown): value is Record<string, unknown> =>
  typeof value === "object" && value !== null;

void test("FACTORY_PRESETS matches every factory preset shipped in products/*/presets", () => {
  const productsRoot = path.resolve(
    import.meta.dirname,
    "..",
    "..",
    "products"
  );
  for (const slug of PRODUCT_SLUGS) {
    if (isComposer(slug)) {
      assert.deepEqual(FACTORY_PRESETS[slug], { categories: [], total: 0 });
      continue;
    }
    const dir = path.join(productsRoot, slug, "presets");
    const files = readdirSync(dir)
      .filter((file) => file.endsWith(".json"))
      .toSorted();
    const grouped = new Map<string, string[]>();
    for (const file of files) {
      const parsed: unknown = JSON.parse(
        readFileSync(path.join(dir, file), "utf-8")
      );
      assert.ok(isRecord(parsed), `${slug}/${file} must be a JSON object`);
      const name = typeof parsed.name === "string" ? parsed.name.trim() : "";
      const category =
        typeof parsed.category === "string" && parsed.category.trim().length > 0
          ? parsed.category.trim()
          : "Uncategorized";
      assert.ok(name.length > 0, `${slug}/${file} missing name`);
      const list = grouped.get(category);
      if (list === undefined) {
        grouped.set(category, [name]);
      } else {
        list.push(name);
      }
    }
    const expectedCategories = [...grouped.entries()]
      .toSorted(([a], [b]) => sortNames(a, b))
      .map(([category, presets]) => ({
        category,
        presets: presets.toSorted(sortNames),
      }));

    const bank = FACTORY_PRESETS[slug];
    assert.equal(
      bank.total,
      files.length,
      `${slug} preset total out of sync — run "npm run presets:sync" in web/`
    );
    assert.deepEqual(
      bank.categories,
      expectedCategories,
      `${slug} preset list out of sync with products/${slug}/presets — run "npm run presets:sync" in web/`
    );
  }
});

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
