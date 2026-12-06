import assert from "node:assert/strict";
import { existsSync, readFileSync } from "node:fs";
import { test } from "node:test";

import { PRODUCTS } from "../lib/catalog.ts";

const HUE_PATTERN = /\bkHue = (?<hue>[\d.]+)f;/u;

void test("each plug-in's editor light is its catalogue hue", () => {
  const checked: string[] = [];
  for (const product of PRODUCTS) {
    const theme = new URL(
      `../../products/${product.slug}/ui/src/theme.h`,
      import.meta.url
    );
    if (!existsSync(theme)) {
      continue;
    }
    const match = HUE_PATTERN.exec(readFileSync(theme, "utf-8"));
    const hueValue = match?.groups?.hue;
    if (hueValue === undefined) {
      continue;
    }
    assert.equal(
      Number(hueValue),
      product.hue,
      `${product.slug}: kHue in ui/src/theme.h must equal its hue in web/lib/catalog.ts; change both together`
    );
    checked.push(product.slug);
  }
  assert.ok(
    checked.includes("livecut-redux"),
    `no editor hue was read for livecut-redux (read: ${checked.join(", ")})`
  );
});
