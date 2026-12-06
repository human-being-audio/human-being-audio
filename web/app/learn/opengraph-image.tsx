import type { ImageResponse } from "next/og";

import { PRODUCTS_BY_SLUG } from "../../lib/catalog.ts";
import { shareImage } from "../share-image.tsx";

export { SHARE_SIZE as size } from "../share-image.tsx";

export const alt =
  "Human Being Audio DSP Field Guides: interactive guides to the DSP inside the studio’s plugins";
export const contentType = "image/png";

const Image = (): ImageResponse =>
  shareImage({
    hue: PRODUCTS_BY_SLUG["pole-field"].hue,
    kicker: "Learn",
    line: "Play the DSP in your browser, then read the math and the C++ that ships.",
    tag: "Free",
    title: "DSP Field Guides",
  });

export default Image;
