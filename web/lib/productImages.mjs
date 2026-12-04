// Static interface screenshots for products without a demo video in PRODUCT_MEDIA (lib/media.mjs).
// tests/media.test.mjs checks that every product has one or the other.
import benchImage from "../../products/bench/press/screenshots/bench-interface.png";
import conduitImage from "../../products/conduit/press/screenshots/conduit-interface.png";
import ligatureImage from "../../products/ligature/press/screenshots/ligature-interface.png";

export const PRODUCT_IMAGES = {
  bench: benchImage,
  conduit: conduitImage,
  ligature: ligatureImage,
};
