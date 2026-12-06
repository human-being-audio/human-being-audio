import { PRODUCTS_BY_SLUG } from "../../../lib/catalog.mjs";
import { SHARE_SIZE, shareImage } from "../../ShareImage";

export const alt = "Painting With Poles, the Pole Field field guide: 14-pole Z-plane morphing and Burg LPC";
export const size = SHARE_SIZE;
export const contentType = "image/png";

export default function Image() {
  return shareImage({
    kicker: "DSP Field Guide · Chapter 01",
    title: "Painting With Poles",
    line: "14-pole Z-plane morphing and Burg LPC imprinting, playable in your browser.",
    hue: PRODUCTS_BY_SLUG["pole-field"].hue,
    tag: "Pole Field",
  });
}
