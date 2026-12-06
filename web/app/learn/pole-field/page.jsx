import { PRODUCTS_BY_SLUG } from "../../../lib/catalog.mjs";
import "../learn.css";
import PoleFieldGuide from "./PoleFieldGuide";
import { pageMeta } from "../../../lib/metadata.mjs";

const poleField = PRODUCTS_BY_SLUG["pole-field"];
// tests/catalog.test.mjs checks these credits against products/pole-field/presets.
const presetCount = Number(/(\d+) factory presets/.exec(poleField.credits)?.[1]);
if (!Number.isInteger(presetCount)) throw new Error("Pole Field credits name no factory preset count");

export const metadata = {
  title: "Painting With Poles: 14-Pole Z-Plane Morphing & Burg LPC",
  description:
    "Interactive two-layer VST & DSP Field Guide for Pole Field: drag poles and zeros on a live unit circle, prove why log-polar beats naive biquad morphing, A/B ADAA2 anti-aliasing, and run live 14th-order Burg LPC audio imprinting in your browser.",
  ...pageMeta("/learn/pole-field"),
};

export default function PoleFieldGuidePage() {
  return <PoleFieldGuide hue={poleField.hue} presetCount={presetCount} />;
}
