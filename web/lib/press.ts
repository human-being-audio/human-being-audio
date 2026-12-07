import type { ProductSlug } from "./catalog.ts";
import { PRODUCTS_BY_SLUG } from "./catalog.ts";
import { PRODUCT_MEDIA } from "./media.ts";
import { PRODUCT_IMAGES } from "./product-images.ts";

export interface PressShot {
  src: string;
  width: number;
  height: number;
  label: string;
  alt: string;
}

// The pictures a plug-in's own page shows, at full size: its demo's gallery, or the interface
// screenshot of a plug-in without a demo. A plug-in with neither has nothing to offer the press.
export const pressShots = (slug: ProductSlug): PressShot[] => {
  const gallery = PRODUCT_MEDIA[slug]?.gallery;
  if (gallery !== undefined && gallery.length > 0) {
    return gallery.map(({ alt, height, label, src, width }) => ({
      alt,
      height,
      label,
      src,
      width,
    }));
  }
  const image = PRODUCT_IMAGES[slug];
  return image === undefined
    ? []
    : [
        {
          alt: PRODUCTS_BY_SLUG[slug].alt,
          height: image.height,
          label: "Interface",
          src: image.src,
          width: image.width,
        },
      ];
};
