import type { Metadata } from "next";

import { PRODUCTS_BY_SLUG } from "../../../lib/catalog.ts";
import { pageMeta } from "../../../lib/metadata.ts";

import "../learn.css";
import PoleFieldGuide from "./pole-field-guide.tsx";

const PRESET_COUNT_PATTERN = /(?<count>\d+) factory presets/u;
const poleField = PRODUCTS_BY_SLUG["pole-field"];
// tests/catalog.test.ts checks these credits against products/pole-field/presets.
const presetCount = Number(
  PRESET_COUNT_PATTERN.exec(poleField.credits)?.groups?.count
);
if (!Number.isInteger(presetCount)) {
  throw new TypeError("Pole Field credits name no factory preset count");
}

export const metadata: Metadata = {
  ...pageMeta("/learn/pole-field"),
  description:
    "Interactive two-layer VST & DSP Field Guide for Pole Field: drag poles and zeros on a live unit circle, prove why log-polar beats naive biquad morphing, A/B ADAA2 anti-aliasing, and run live 14th-order Burg LPC audio imprinting in your browser.",
  title: "Painting With Poles: 14-Pole Z-Plane Morphing & Burg LPC",
};

const PoleFieldGuidePage = () => (
  <PoleFieldGuide hue={poleField.hue} presetCount={presetCount} />
);

export default PoleFieldGuidePage;
