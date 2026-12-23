import type { StaticImageData } from "next/image";

import type { ProductSlug } from "./catalog.ts";

// The linked heading already names the product. Film posters carry a second title.
export const cardPicture = (slug: ProductSlug): StaticImageData => ({
  height: 1080,
  src: `/media/${slug}/${slug}-card.webp`,
  width: 1920,
});
