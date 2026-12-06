import assert from "node:assert/strict";
import { existsSync, readFileSync } from "node:fs";
import { test } from "node:test";
import { PRODUCTS } from "../lib/catalog.mjs";

test("each plug-in's editor light is its catalogue hue", () => {
  const checked = [];
  for (const product of PRODUCTS) {
    const theme = new URL(`../../products/${product.slug}/ui/src/theme.h`, import.meta.url);
    if (!existsSync(theme)) continue;
    const hue = readFileSync(theme, "utf8").match(/\bkHue = ([\d.]+)f;/);
    if (!hue) continue;
    assert.equal(
      Number(hue[1]),
      product.hue,
      `${product.slug}: kHue in ui/src/theme.h must equal its hue in web/lib/catalog.mjs; change both together`,
    );
    checked.push(product.slug);
  }
  assert.ok(checked.includes("livecut-redux"), `no editor hue was read for livecut-redux (read: ${checked.join(", ")})`);
});
