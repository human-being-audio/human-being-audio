import { readdirSync, readFileSync, writeFileSync } from "node:fs";
import path from "node:path";

import { isComposer, PRODUCT_SLUGS } from "../lib/catalog.ts";
import type { ProductSlug } from "../lib/catalog.ts";
import type { ProductPresetBank } from "../lib/presets.ts";

const root = path.resolve(import.meta.dirname, "..", "..");
const outPath = path.join(root, "web", "lib", "factory-presets.json");

const sortNames = (left: string, right: string): number =>
  left.localeCompare(right, "en", { numeric: true, sensitivity: "base" });

const isRecord = (value: unknown): value is Record<string, unknown> =>
  typeof value === "object" && value !== null;

const readBank = (slug: ProductSlug): ProductPresetBank => {
  if (isComposer(slug)) {
    return { categories: [], total: 0 };
  }
  const dir = path.join(root, "products", slug, "presets");
  const files = readdirSync(dir)
    .filter((file) => file.endsWith(".json"))
    .toSorted();
  const byCategory = new Map<string, string[]>();
  for (const file of files) {
    const parsed: unknown = JSON.parse(
      readFileSync(path.join(dir, file), "utf-8")
    );
    if (!isRecord(parsed)) {
      throw new Error(`Expected object in products/${slug}/presets/${file}`);
    }
    const name = typeof parsed.name === "string" ? parsed.name.trim() : "";
    const category =
      typeof parsed.category === "string" && parsed.category.trim().length > 0
        ? parsed.category.trim()
        : "Uncategorized";
    if (name.length === 0) {
      throw new Error(
        `Missing preset name in products/${slug}/presets/${file}`
      );
    }
    const list = byCategory.get(category);
    if (list === undefined) {
      byCategory.set(category, [name]);
    } else {
      list.push(name);
    }
  }
  const categories = [...byCategory.entries()]
    .toSorted(([a], [b]) => sortNames(a, b))
    .map(([category, presets]) => ({
      category,
      presets: presets.toSorted(sortNames),
    }));
  return { categories, total: files.length };
};

const banks = Object.fromEntries(
  PRODUCT_SLUGS.map((slug) => [slug, readBank(slug)])
);

writeFileSync(outPath, `${JSON.stringify(banks, null, 2)}\n`, "utf-8");
const total = Object.values(banks).reduce((sum, bank) => sum + bank.total, 0);
console.log(
  `Wrote ${PRODUCT_SLUGS.length} factory preset banks (${total} presets) to web/lib/factory-presets.json`
);
