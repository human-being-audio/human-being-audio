import type { ImageResponse } from "next/og";

import { PRODUCTS_BY_SLUG } from "../../lib/catalog.ts";
import { shareImage } from "../share-image.tsx";

export { SHARE_SIZE as size } from "../share-image.tsx";

export const alt =
  "Human Being Audio Field Guides · From the sound to the source";
export const contentType = "image/png";

const Image = (): ImageResponse =>
  shareImage({
    hue: PRODUCTS_BY_SLUG["pole-field"].hue,
    kicker: "Learn",
    line: "Hear the technique, try it in a track and discover the code behind it.",
    tag: "Free",
    title: "Field Guides",
  });

export default Image;
