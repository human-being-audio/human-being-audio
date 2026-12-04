import { PRODUCTS } from "../lib/catalog.mjs";
import { BUNDLE, formatPrice, priceOf } from "../lib/store.mjs";
import { SHARE_SIZE, shareImage } from "./ShareImage";

export const alt = "Human Being Audio: open-source audio plugins";
export const size = SHARE_SIZE;
export const contentType = "image/png";

export default function Image() {
  const free = PRODUCTS.filter((p) => p.tier === "free").length;
  return shareImage({
    kicker: `${PRODUCTS.length} plugins · ${free} free`,
    title: "Human Being Audio",
    line: "Bass synths, drum and kick synths, a break slicer, chord and spectral effects and MIDI writers.",
    hue: PRODUCTS[0].hue,
    tag: `All for ${formatPrice(priceOf(BUNDLE))}`,
  });
}
