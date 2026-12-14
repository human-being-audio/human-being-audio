import { readdirSync, readFileSync } from "node:fs";
import path from "node:path";

import { Result, Schema } from "effect";

import { isComposer } from "../lib/catalog.ts";
import type { ProductSlug } from "../lib/catalog.ts";
import type { ProductPresetBank } from "../lib/presets.ts";

const products = path.resolve(import.meta.dirname, "..", "..", "products");

// What the site lists of a factory preset: its name, and the category the library files it under,
// "Uncategorized" when it names none.
const PresetFile = Schema.Struct({
  category: Schema.optionalKey(Schema.String),
  name: Schema.String.check(
    Schema.isPattern(/\S/u, {
      message: "a preset is listed by its name: give it one",
    })
  ),
});

const decodePreset = Schema.decodeUnknownResult(
  Schema.fromJsonString(PresetFile),
  {
    errors: "all",
    reportInput: true,
  }
);

const sortNames = (left: string, right: string): number =>
  left.localeCompare(right, "en", { numeric: true, sensitivity: "base" });

// A plug-in's factory presets as its page lists them: by category, each in name order.
export const readBank = (slug: ProductSlug): ProductPresetBank => {
  if (isComposer(slug)) {
    return { categories: [], total: 0 };
  }
  const dir = path.join(products, slug, "presets");
  const files = readdirSync(dir)
    .filter((file) => file.endsWith(".json"))
    .toSorted();
  const byCategory = new Map<string, string[]>();
  for (const file of files) {
    const decoded = decodePreset(readFileSync(path.join(dir, file), "utf-8"));
    if (Result.isFailure(decoded)) {
      throw new Error(
        `products/${slug}/presets/${file} is not a preset the site can list:\n${decoded.failure.message}`
      );
    }
    const name = decoded.success.name.trim();
    const named = decoded.success.category?.trim() ?? "";
    const category = named.length > 0 ? named : "Uncategorized";
    byCategory.set(category, [...(byCategory.get(category) ?? []), name]);
  }
  const categories = [...byCategory.entries()]
    .toSorted(([a], [b]) => sortNames(a, b))
    .map(([category, presets]) => ({
      category,
      presets: presets.toSorted(sortNames),
    }));
  return { categories, total: files.length };
};
