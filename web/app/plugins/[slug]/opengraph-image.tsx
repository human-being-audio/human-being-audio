import { notFound } from "next/navigation";
import type { ImageResponse } from "next/og";

import {
  isProductSlug,
  PRODUCT_SLUGS,
  PRODUCTS_BY_SLUG,
} from "../../../lib/catalog.ts";
import { formatPrice } from "../../../lib/store.ts";
import { shareImage } from "../../share-image.tsx";

export { SHARE_SIZE as size } from "../../share-image.tsx";
export const alt = "A Human Being Audio plugin";
export const contentType = "image/png";

// Drawn once per plug-in at build time, like the pages themselves.
export const generateStaticParams = () =>
  PRODUCT_SLUGS.map((slug) => ({ slug }));

interface OpenGraphImageProps {
  params: Promise<{ slug: string }>;
}

const Image = async ({
  params,
}: OpenGraphImageProps): Promise<ImageResponse> => {
  const { slug } = await params;
  if (!isProductSlug(slug)) {
    notFound();
  }
  const product = PRODUCTS_BY_SLUG[slug];
  return shareImage({
    hue: product.hue,
    kicker: product.kind,
    line: product.tagline,
    tag: product.tier === "free" ? "Free" : formatPrice(product.price),
    title: product.name,
  });
};

export default Image;
