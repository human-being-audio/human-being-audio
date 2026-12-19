import type { ImageResponse } from "next/og";

import { PRODUCTS } from "../lib/catalog.ts";
import { BUNDLE, formatPrice, priceOf } from "../lib/store.ts";
import { shareImage } from "./share-image.tsx";

export { SHARE_SIZE as size } from "./share-image.tsx";
export const alt = "Human Being Audio: source-available audio plugins";
export const contentType = "image/png";

const Image = (): ImageResponse => {
  const free = PRODUCTS.filter((p) => p.tier === "free").length;
  return shareImage({
    hue: PRODUCTS[0].hue,
    kicker: `${PRODUCTS.length} plugins · ${free} free`,
    line: "Bass synths, drum and kick synths, a drum machine, a break slicer, and chord and spectral effects.",
    tag: `All for ${formatPrice(priceOf(BUNDLE))}`,
    title: "Human Being Audio",
  });
};

export default Image;
