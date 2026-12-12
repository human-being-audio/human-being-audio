import type { Metadata } from "next";

import type { Product } from "./catalog.ts";
import { STUDIO } from "./catalog.ts";
import { formatPrice } from "./store.ts";
import { pluginPath } from "./structured-data.ts";

export interface ShareCardImage {
  url: string;
  width: number;
  height: number;
  type: string;
  alt: string;
}

export const SHARE_SIZE = { height: 630, width: 1200 } as const;

// A route that sets openGraph replaces the layout's whole object, so every page names its
// canonical path here once: og:url then always matches it, beside the site's og:type and name.
export const pageMeta = (
  pagePath: string,
  image?: ShareCardImage
): Pick<Metadata, "alternates" | "openGraph"> => ({
  alternates: { canonical: pagePath },
  openGraph: {
    siteName: STUDIO.publisher,
    type: "website",
    url: pagePath,
    ...(image === undefined ? {} : { images: [image] }),
  },
});

export const priceTag = (product: Product): string =>
  product.tier === "free" ? "Free" : formatPrice(product.price);

// A plug-in's share card is a route of its own (app/plugins/[slug]/share-card.png), not an
// opengraph-image file, because a file's alt is one string for every plug-in.
export const pluginCard = (product: Product): ShareCardImage => ({
  ...SHARE_SIZE,
  alt: `${product.name}, ${product.kind}, by Human Being Audio. ${product.tagline} ${priceTag(product)}.`,
  type: "image/png",
  url: `${pluginPath(product.slug)}/share-card.png`,
});

export const lessonCard = (
  product: Product,
  title: string
): ShareCardImage => ({
  url: `/learn/${product.slug}/poster.webp`,
  alt: `${product.name} · ${title}`,
  width: 1920,
  height: 1080,
  type: "image/webp",
});
