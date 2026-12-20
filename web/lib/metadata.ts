import type { Metadata } from "next";

import type { Product, ProductSlug } from "./catalog.ts";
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

export const SITE_TITLE = "Human Being Audio · Source-available audio plugins";
export const SITE_DESCRIPTION =
  "Source-available audio plugins for macOS, Windows and Ubuntu: synths, drums, filters and effects in VST3, Audio Unit, CLAP and standalone.";
export const TITLE_SUFFIX = ` · ${STUDIO.publisher}`;
export const MAX_TITLE_LENGTH = 60;
export const MAX_DESCRIPTION_LENGTH = 160;

// Fallback share card for routes without a bespoke opengraph-image or product card.
// Must match app/opengraph-image.tsx's alt so every shared page carries an image.
export const ROOT_SHARE_IMAGE: ShareCardImage = {
  ...SHARE_SIZE,
  alt: "Human Being Audio: source-available audio plugins",
  type: "image/png",
  url: "/opengraph-image",
};

// A route that sets openGraph replaces the layout's whole object, so every page names its
// canonical path here once: og:url then always matches it, beside the site's og:type and name.
// Pass `null` only for segments that ship their own opengraph-image.tsx file (root `/` and `/learn`).
export const pageMeta = (
  pagePath: string,
  image: ShareCardImage | null = ROOT_SHARE_IMAGE
): Pick<Metadata, "alternates" | "openGraph" | "twitter"> => ({
  alternates: { canonical: pagePath },
  openGraph: {
    siteName: STUDIO.publisher,
    type: "website",
    url: pagePath,
    ...(image === null ? {} : { images: [image] }),
  },
  ...(image === null
    ? {}
    : {
        twitter: {
          card: "summary_large_image",
          images: [{ alt: image.alt, url: image.url }],
        },
      }),
});

export const priceTag = (product: Product): string =>
  product.tier === "free" ? "Free" : formatPrice(product.price);

// Concise search-snippet kinds for products whose full `name · kind · Human Being Audio`
// title would exceed 60 characters and be cut off in search results.
const SHORT_KIND: Partial<Record<ProductSlug, string>> = {
  aperture: "Velvet & shimmer reverb",
  bench: "Multiband modular FX",
  strand: "Additive synthesizer",
  soliton: "Spectral synthesizer",
  varactor: "Wavefolding synthesizer",
  sistrum: "Hi-hat and cymbal synthesizer",
  kindred: "Sample browser and drum sampler",
  vitrelith: "Physical-modeling synth",
  conduit: "Sub phase-lock FX",
  continuum: "Spectral echo FX",
  coriolis: "Morphing space FX",
  crestline: "Multiband limiter",
  cutline: "Drum machine & sequencer",
  diptych: "Dual filter & mod matrix",
  halide: "Wavetable & FM synth",
  "prism-vein": "Chord resonator",
  recoil: "Ballistic pitch synth",
  remanence: "Physical tape & dub echo",
  tessera: "Granular synthesizer",
  valence: "VA & wavetable synth",
  vernier: "Grit sampler & filter",
};

const MAX_ROUTE_TITLE_LENGTH = MAX_TITLE_LENGTH - TITLE_SUFFIX.length;

export const productPageTitle = (
  product: Pick<Product, "kind" | "name" | "slug">
): string => {
  const full = `${product.name} · ${product.kind}`;
  if (full.length <= MAX_ROUTE_TITLE_LENGTH) {
    return full;
  }
  const shortKind = SHORT_KIND[product.slug];
  if (shortKind !== undefined) {
    const shortened = `${product.name} · ${shortKind}`;
    if (shortened.length <= MAX_ROUTE_TITLE_LENGTH) {
      return shortened;
    }
  }
  return product.name.slice(0, MAX_ROUTE_TITLE_LENGTH);
};

export const productPageDescription = (product: Product): string => {
  const price = priceTag(product);
  const openness = product.license.startsWith("GPL-")
    ? "open source"
    : "source-available";
  const candidates = [
    `${product.tagline} ${price}, ${openness}. VST3, AU, CLAP & standalone for macOS, Windows and Ubuntu.`,
    `${product.tagline} ${price}, ${openness} — VST3, AU, CLAP & standalone.`,
    `${product.tagline} ${price}, ${openness} audio plugin.`,
    product.tagline,
  ];
  for (const candidate of candidates) {
    if (candidate.length <= MAX_DESCRIPTION_LENGTH) {
      return candidate;
    }
  }
  return product.tagline.slice(0, MAX_DESCRIPTION_LENGTH);
};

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
