import assert from "node:assert/strict";
import { existsSync, readFileSync } from "node:fs";
import { test } from "node:test";

import { isComposer, PRODUCTS } from "../lib/catalog.ts";
import { oklchToHex } from "../lib/color.ts";

const HUE_PATTERN = /\bkHue = (?<hue>[\d.]+)f;/u;

void test("each plug-in's editor light is its catalogue hue", () => {
  const checked: string[] = [];
  for (const product of PRODUCTS) {
    if (isComposer(product.slug)) {
      const roll = readFileSync(
        new URL(`../../products/${product.slug}/Roll.h`, import.meta.url),
        "utf-8"
      );
      const rgb = oklchToHex(0.86184, 0.12, product.hue).slice(1);
      assert.ok(
        roll.includes(`accent{0xff${rgb}}`),
        `Match ${product.slug} to the piano roll’s accent`
      );
      checked.push(product.slug);
      continue;
    }
    const theme = new URL(
      `../../products/${product.slug}/ui/src/theme.h`,
      import.meta.url
    );
    assert.ok(
      existsSync(theme),
      `${product.slug}: missing products/${product.slug}/ui/src/theme.h`
    );
    const match = HUE_PATTERN.exec(readFileSync(theme, "utf-8"));
    const hueValue = match?.groups?.hue;
    assert.ok(
      hueValue !== undefined,
      `${product.slug}: ui/src/theme.h must declare kHue matching web/lib/catalog.ts`
    );
    assert.equal(
      Number(hueValue),
      product.hue,
      `${product.slug}: kHue in ui/src/theme.h must equal its hue in web/lib/catalog.ts; change both together`
    );
    checked.push(product.slug);
  }
  assert.equal(checked.length, PRODUCTS.length);
});
