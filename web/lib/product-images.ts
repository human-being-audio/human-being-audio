// Static interface screenshots for products without a demo video in PRODUCT_MEDIA (lib/media.ts).
// tests/media.test.ts checks that every product has one or the other.
import type { StaticImageData } from "next/image";

import catenaryInterface from "../../products/catenary/press/screenshots/catenary-interface.png";
import vernierImage from "../../products/vernier/press/screenshots/vernier-interface.png";
import type { ProductSlug } from "./catalog.ts";

export const PRODUCT_IMAGES: Partial<Record<ProductSlug, StaticImageData>> = {
  catenary: catenaryInterface,
  vernier: vernierImage,
};
