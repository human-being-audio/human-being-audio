// Static interface screenshots for products without a demo video in PRODUCT_MEDIA (lib/media.ts).
// tests/media.test.ts checks that every product has one or the other.
import type { StaticImageData } from "next/image";

import apertureImage from "../../products/aperture/press/screenshots/aperture-interface.png";
import benchImage from "../../products/bench/press/screenshots/bench-interface.png";
import conduitImage from "../../products/conduit/press/screenshots/conduit-interface.png";
import crestlineImage from "../../products/crestline/press/screenshots/crestline-interface.png";
import diptychImage from "../../products/diptych/press/screenshots/diptych-interface.png";
import ligatureImage from "../../products/ligature/press/screenshots/ligature-interface.png";
import recoilImage from "../../products/recoil/press/screenshots/recoil-interface.png";
import remanenceImage from "../../products/remanence/press/screenshots/remanence-interface.png";
import tesseraImage from "../../products/tessera/press/screenshots/tessera-interface.png";
import type { ProductSlug } from "./catalog.ts";

export const PRODUCT_IMAGES: Partial<Record<ProductSlug, StaticImageData>> = {
  aperture: apertureImage,
  bench: benchImage,
  conduit: conduitImage,
  crestline: crestlineImage,
  diptych: diptychImage,
  ligature: ligatureImage,
  recoil: recoilImage,
  remanence: remanenceImage,
  tessera: tesseraImage,
};
