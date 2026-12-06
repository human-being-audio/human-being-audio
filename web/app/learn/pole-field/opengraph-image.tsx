import type { ImageResponse } from "next/og";

import { PRODUCTS_BY_SLUG } from "../../../lib/catalog.ts";
import { shareImage } from "../../share-image.tsx";

export { SHARE_SIZE as size } from "../../share-image.tsx";

export const alt =
  "Painting With Poles, the Pole Field field guide: 14-pole Z-plane morphing and Burg LPC";
export const contentType = "image/png";

const Image = (): ImageResponse =>
  shareImage({
    hue: PRODUCTS_BY_SLUG["pole-field"].hue,
    kicker: "DSP Field Guide · Chapter 01",
    line: "14-pole Z-plane morphing and Burg LPC imprinting, playable in your browser.",
    tag: "Pole Field",
    title: "Painting With Poles",
  });

export default Image;
