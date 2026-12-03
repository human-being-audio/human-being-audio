// Static interface screenshots for products without a demo video in PRODUCT_MEDIA (lib/media.mjs).
// tests/media.test.mjs checks that every product has one or the other.
import benchImage from "../../products/bench/press/screenshots/bench-interface.png";
import continuumImage from "../../products/continuum/press/screenshots/continuum-interface.png";
import ligatureImage from "../../products/ligature/press/screenshots/ligature-interface.png";
import valenceImage from "../../products/valence/press/screenshots/valence-interface.png";

export const PRODUCT_IMAGES = {
  bench: benchImage,
  continuum: continuumImage,
  ligature: ligatureImage,
  valence: valenceImage,
};
