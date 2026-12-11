import type { ProductSlug } from "./catalog.ts";
import rawPresets from "./factory-presets.json" with { type: "json" };

export interface PresetCategoryGroup {
  readonly category: string;
  readonly presets: readonly string[];
}

export interface ProductPresetBank {
  readonly total: number;
  readonly kind: "presets" | "songs";
  readonly categories: readonly PresetCategoryGroup[];
}

// Generated from products/*/presets/*.json via `npm run presets:sync` and enforced by
// web/tests/presets.test.ts so ISR plug-in pages list every shipped preset with zero disk I/O.
export const FACTORY_PRESETS: Record<ProductSlug, ProductPresetBank> = {
  aperture: {
    ...rawPresets.aperture,
    kind: "presets",
  },
  bench: {
    ...rawPresets.bench,
    kind: "presets",
  },
  catenary: {
    ...rawPresets.catenary,
    kind: "presets",
  },
  conduit: {
    ...rawPresets.conduit,
    kind: "presets",
  },
  continuum: {
    ...rawPresets.continuum,
    kind: "presets",
  },
  coriolis: {
    ...rawPresets.coriolis,
    kind: "presets",
  },
  crestline: {
    ...rawPresets.crestline,
    kind: "presets",
  },
  cutline: {
    ...rawPresets.cutline,
    kind: "presets",
  },
  datum: {
    ...rawPresets.datum,
    kind: "presets",
  },
  diptych: {
    ...rawPresets.diptych,
    kind: "presets",
  },
  halide: {
    ...rawPresets.halide,
    kind: "presets",
  },
  ligature: {
    ...rawPresets.ligature,
    kind: "songs",
  },
  lineage: {
    ...rawPresets.lineage,
    kind: "presets",
  },
  "livecut-redux": {
    ...rawPresets["livecut-redux"],
    kind: "presets",
  },
  "pole-field": {
    ...rawPresets["pole-field"],
    kind: "presets",
  },
  "prism-vein": {
    ...rawPresets["prism-vein"],
    kind: "presets",
  },
  recoil: {
    ...rawPresets.recoil,
    kind: "presets",
  },
  remanence: {
    ...rawPresets.remanence,
    kind: "presets",
  },
  "strike-body": {
    ...rawPresets["strike-body"],
    kind: "presets",
  },
  tessera: {
    ...rawPresets.tessera,
    kind: "presets",
  },
  "torus-glide": {
    ...rawPresets["torus-glide"],
    kind: "presets",
  },
  "tract-form": {
    ...rawPresets["tract-form"],
    kind: "presets",
  },
  valence: {
    ...rawPresets.valence,
    kind: "presets",
  },
  vernier: {
    ...rawPresets.vernier,
    kind: "presets",
  },
};
