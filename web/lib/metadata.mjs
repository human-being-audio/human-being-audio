import { STUDIO } from "./catalog.mjs";
import { formatPrice } from "./store.mjs";
import { pluginPath } from "./structuredData.mjs";

export const SHARE_SIZE = { width: 1200, height: 630 };

// A route that sets openGraph replaces the layout's whole object, so every page names its
// canonical path here once: og:url then always matches it, beside the site's og:type and name.
export const pageMeta = (path, image) => ({
  alternates: { canonical: path },
  openGraph: { type: "website", siteName: STUDIO.publisher, url: path, ...(image && { images: [image] }) },
});

export const priceTag = (product) => (product.tier === "free" ? "Free" : formatPrice(product.price));

// A plug-in's share card is a route of its own (app/plugins/[slug]/share-card.png), not an
// opengraph-image file, because a file's alt is one string for every plug-in.
export const pluginCard = (product) => ({
  url: `${pluginPath(product.slug)}/share-card.png`,
  ...SHARE_SIZE,
  type: "image/png",
  alt: `${product.name}, ${product.kind}, by Human Being Audio. ${product.tagline} ${priceTag(product)}.`,
});
