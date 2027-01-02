import type { Metadata } from "next";

import type { Chapter } from "./blind-corner.ts";
import type { Product, ProductSlug } from "./catalog.ts";
import { STUDIO } from "./catalog.ts";
import { PAID_PRODUCTS_LISTED } from "./listing.ts";
import { BUNDLE, formatPrice, priceOf } from "./store.ts";
import { lessonPath, pluginPath } from "./structured-data.ts";

export interface ShareCardImage {
  url: string;
  width: number;
  height: number;
  type: string;
  alt: string;
}

export interface ShareCardCopy {
  hue: number;
  kicker: string;
  line: string;
  tag: string;
  title: string;
}

export const SHARE_SIZE = { height: 630, width: 1200 } as const;

export const SITE_TITLE = "Human Being Audio · Source-available audio plugins";

export const siteDescription = (
  paidListed: boolean = PAID_PRODUCTS_LISTED
): string =>
  paidListed
    ? "Synths, drums and effects for macOS, Windows and Ubuntu. VST3, CLAP and standalone, plus AU on Mac and AAX Native for Pro Tools on Mac and Windows."
    : "Free, source-available audio plugins: break slicer, kick synth, filter, tape echo & MIDI composer. VST3, AU, AAX, CLAP & standalone (macOS, Windows, Ubuntu).";

export const pluginsPageDescription = (
  paidListed: boolean = PAID_PRODUCTS_LISTED
): string =>
  paidListed
    ? "Browse all source-available audio plugins: synths, drums, filters and effects in VST3, AU, AAX, CLAP and standalone for macOS, Windows and Ubuntu."
    : "Browse all free, source-available audio plugins: break slicer, kick synth, morphing filter, tape echo and MIDI composer in VST3, AU, AAX, CLAP and standalone.";

export const SITE_DESCRIPTION = siteDescription();
export const TITLE_SUFFIX = ` · ${STUDIO.publisher}`;
export const MAX_TITLE_LENGTH = 60;
export const MAX_DESCRIPTION_LENGTH = 160;

export const rootShareCard = (
  products: readonly Product[],
  paidListed: boolean = PAID_PRODUCTS_LISTED
): ShareCardCopy => {
  const free = products.filter((p) => p.tier === "free").length;
  const hue = products[0]?.hue ?? 200;
  if (paidListed) {
    return {
      hue,
      kicker: `${products.length} plugins · ${free} free`,
      line: "Bass synths, drum and kick synths, a drum machine, a break slicer, and chord and spectral effects.",
      tag: `All for ${formatPrice(priceOf(BUNDLE))}`,
      title: STUDIO.publisher,
    };
  }
  return {
    hue,
    kicker: `${free} free plugins`,
    line: "A break slicer, a kick synth, a morphing filter, a tape echo and an experimental MIDI composer.",
    tag: "Free",
    title: STUDIO.publisher,
  };
};

// Fallback share card for routes without a bespoke opengraph-image or product card.
// Must match app/opengraph-image.tsx's alt so every shared page carries an image.
export const ROOT_SHARE_IMAGE: ShareCardImage = {
  ...SHARE_SIZE,
  alt: "Human Being Audio: source-available audio plugins",
  type: "image/png",
  url: "/opengraph-image",
};

export interface PageMetaOptions {
  readonly modifiedTime?: string | undefined;
  readonly publishedTime?: string | undefined;
  readonly type?: "website" | "article" | undefined;
}

const RELEASE_ATOM_FEED = [
  {
    title: `${STUDIO.publisher} releases`,
    url: `${STUDIO.repository}/releases.atom`,
  },
];

// A route that sets openGraph replaces the layout's whole object, so every page names its
// canonical path here once: og:url then always matches it, beside the site's og:type, locale
// and name, plus Atom feed autodiscovery.
// Pass `null` only for segments that ship their own opengraph-image.tsx file (root `/` and `/learn`).
export const pageMeta = (
  pagePath: string,
  image: ShareCardImage | null = ROOT_SHARE_IMAGE,
  options: PageMetaOptions = {}
): Pick<Metadata, "alternates" | "openGraph" | "twitter"> => {
  const { modifiedTime, publishedTime, type = "website" } = options;
  const openGraphBase = {
    locale: "en_US",
    siteName: STUDIO.publisher,
    url: pagePath,
    ...(image === null ? {} : { images: [image] }),
  };
  return {
    alternates: {
      canonical: pagePath,
      types: { "application/atom+xml": RELEASE_ATOM_FEED },
    },
    openGraph:
      type === "article"
        ? {
            ...openGraphBase,
            ...(modifiedTime === undefined ? {} : { modifiedTime }),
            ...(publishedTime === undefined ? {} : { publishedTime }),
            type: "article",
          }
        : {
            ...openGraphBase,
            type: "website",
          },
    ...(image === null
      ? {}
      : {
          twitter: {
            card: "summary_large_image",
            images: [{ alt: image.alt, url: image.url }],
          },
        }),
  };
};

export const priceTag = (product: Product): string =>
  product.tier === "free" ? "Free" : formatPrice(product.price);

// Concise search-snippet kinds for products whose full `name · kind · Human Being Audio`
// (or free-prefixed) title would exceed 60 characters and be cut off in search results.
const SHORT_KIND: Partial<Record<ProductSlug, string>> = {
  afterbar: "AI MIDI composer",
  lumenverb: "Velvet & shimmer reverb",
  backplane: "Multiband modular FX",
  "phase-weld": "Sub phase-lock FX",
  resolvent: "Spectral echo FX",
  "orbit-tension": "Morphing space FX",
  "peak-mantle": "Multiband limiter",
  cutline: "Drum machine & sequencer",
  diptych: "Dual filter & mod matrix",
  nitride: "Wavetable & FM synth",
  kindred: "Drum sampler & sample map",
  "prism-vein": "Chord resonator",
  hitglide: "Ballistic pitch synth",
  sendust: "Tape & dub echo",
  hatflux: "Hi-hat & cymbal synth",
  "hba-g96": "Granular synthesizer",
  "hba-2x9": "VA & wavetable synth",
  kymogram: "Grit sampler & filter",
  vitrelith: "Physical-modeling synth",
};

const MAX_ROUTE_TITLE_LENGTH = MAX_TITLE_LENGTH - TITLE_SUFFIX.length;

const lowercaseLeadingWord = (text: string): string =>
  /^[A-Z][a-z]/u.test(text) ? `${text[0].toLowerCase()}${text.slice(1)}` : text;

export const productPageTitle = (
  product: Pick<Product, "kind" | "name" | "slug" | "tier">
): string => {
  const shortKind = SHORT_KIND[product.slug];
  const descriptors =
    product.tier === "free"
      ? [
          `Free ${lowercaseLeadingWord(product.kind)}`,
          ...(shortKind === undefined
            ? []
            : [`Free ${lowercaseLeadingWord(shortKind)}`]),
          product.kind,
          ...(shortKind === undefined ? [] : [shortKind]),
        ]
      : [product.kind, ...(shortKind === undefined ? [] : [shortKind])];
  for (const descriptor of descriptors) {
    const candidate = `${product.name} · ${descriptor}`;
    if (candidate.length <= MAX_ROUTE_TITLE_LENGTH) {
      return candidate;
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
    `${product.tagline} ${price}, ${openness}. VST3, AU, AAX, CLAP & standalone for macOS, Windows & Linux.`,
    `${product.tagline} ${price}, ${openness} VST3/AU/AAX/CLAP for macOS, Windows & Linux.`,
    `${product.tagline} ${price} VST3/AU/AAX/CLAP plugin for macOS, Windows & Linux.`,
    `${product.tagline} ${price}, ${openness} — VST3, AU, AAX, CLAP & standalone.`,
    `${product.tagline} ${price}. AAX Native for Pro Tools on Mac and Windows.`,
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
  ...SHARE_SIZE,
  alt: `${product.name} · ${title}`,
  type: "image/png",
  url: `${lessonPath(product.slug)}/share-card.png`,
});

export const courseCard = (
  chapter: Pick<Chapter, "slug" | "title">
): ShareCardImage => ({
  ...SHARE_SIZE,
  alt: `Blind Corner · ${chapter.title}`,
  type: "image/png",
  url: `/learn/blind-corner/${chapter.slug}/share-card.png`,
});
