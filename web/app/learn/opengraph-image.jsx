import { PRODUCTS_BY_SLUG } from "../../lib/catalog.mjs";
import { SHARE_SIZE, shareImage } from "../ShareImage";

export const alt = "Human Being Audio DSP Field Guides: interactive guides to the DSP inside the studio’s plugins";
export const size = SHARE_SIZE;
export const contentType = "image/png";

export default function Image() {
  return shareImage({
    kicker: "Learn",
    title: "DSP Field Guides",
    line: "Play the DSP in your browser, then read the math and the C++ that ships.",
    hue: PRODUCTS_BY_SLUG["pole-field"].hue,
    tag: "Free",
  });
}
