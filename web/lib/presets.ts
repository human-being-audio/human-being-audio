import type { ProductSlug } from "./catalog.ts";
import rawPresets from "./factory-presets.json" with { type: "json" };

export interface PresetCategoryGroup {
  readonly category: string;
  readonly presets: readonly string[];
}

export interface ProductPresetBank {
  readonly total: number;
  readonly categories: readonly PresetCategoryGroup[];
}

// Generated from products/*/presets/*.json via `npm run presets:sync` and enforced by
// web/tests/contracts.test.ts so ISR plug-in pages list every shipped preset with zero disk I/O.
export const FACTORY_PRESETS: Record<ProductSlug, ProductPresetBank> =
  rawPresets;
