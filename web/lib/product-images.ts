// Static interface screenshots for products without a demo video in PRODUCT_MEDIA (lib/media.ts).
// tests/media.test.ts checks that every product has one or the other.
import type { StaticImageData } from "next/image";

import type { ProductSlug } from "./catalog.ts";

export const PRODUCT_IMAGES: Partial<Record<ProductSlug, StaticImageData>> = {};

// The linked heading already names the product. Film posters carry a second title.
export const cardPicture = (slug: ProductSlug): StaticImageData =>
  PRODUCT_IMAGES[slug] ?? {
    src: `/media/${slug}/${slug}-card.webp`,
    width: 1920,
    height: 1080,
  };
