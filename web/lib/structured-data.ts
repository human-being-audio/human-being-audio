// schema.org JSON-LD for the catalogue, plug-in pages, and films: what search engines show as the
// product's name, price, platforms, video and version. Built from the same data the pages render.
import { PLATFORMS, STUDIO, STUDIO_CHANNELS } from "./catalog.ts";
import type { Product, StudioChannel } from "./catalog.ts";
import type { ProductRelease } from "./releases.ts";

const absolute = (path: string): string => new URL(path, STUDIO.website).href;
export const pluginPath = (slug: string): string => `/plugins/${slug}`;

// Commit date of #470, when all eight playable Field Guide films were published.
export const FIELD_GUIDE_UPLOAD_DATE = "2026-12-12T00:00:00Z";

export const ISO_DATETIME_WITH_TIMEZONE =
  /^\d{4}-\d{2}-\d{2}T\d{2}:\d{2}:\d{2}(?:\.\d+)?(?:Z|[+-]\d{2}:\d{2})$/u;

const logo = {
  "@type": "ImageObject",
  height: 192,
  url: absolute("/logo.png"),
  width: 192,
} as const;

export const organizationSameAs = (
  channels: readonly StudioChannel[] = STUDIO_CHANNELS
): string[] => [STUDIO.repository, ...channels.map(({ href }) => href)];

const publisher = {
  "@id": absolute("/#organization"),
  "@type": "Organization",
  logo,
  name: STUDIO.publisher,
  sameAs: organizationSameAs(),
  url: STUDIO.website,
} as const;

export const organizationJsonLd = (): Record<string, unknown> => ({
  "@context": "https://schema.org",
  ...publisher,
});

const nonEmpty = (value: string | undefined): string | undefined =>
  value !== undefined && value.length > 0 ? value : undefined;

const isoDuration = (totalSeconds: number): string => {
  const whole = Math.max(0, Math.round(totalSeconds));
  const minutes = Math.floor(whole / 60);
  const seconds = whole % 60;
  return minutes > 0 ? `PT${minutes}M${seconds}S` : `PT${seconds}S`;
};

// `price` is the catalogue price (studio.json), whether or not this deployment's store is open:
// free plug-ins offer at 0 (and expose downloadUrl), paid ones at their price. It is offered as
// its card offers it: with a public release, or while the release feed can't be read (an outage
// never takes Buy away). With no release there is no offer, as nothing is sold as a pre-order.
// Ratings are intentionally omitted until real user reviews exist.
export const productJsonLd = (
  product: Product,
  release: ProductRelease | undefined,
  image: string | undefined,
  unavailable = false
): Record<string, unknown> => {
  const url = absolute(pluginPath(product.slug));
  const modified = nonEmpty(release?.date);
  const firstPublished = nonEmpty(release?.firstDate) ?? modified;
  const downloadUrl =
    product.tier === "free" ? nonEmpty(release?.url) : undefined;
  return {
    "@context": "https://schema.org",
    "@type": "SoftwareApplication",
    applicationCategory: "MultimediaApplication",
    applicationSubCategory: product.kind,
    dateModified: modified,
    datePublished: firstPublished,
    description: product.tagline,
    ...(downloadUrl === undefined ? {} : { downloadUrl }),
    image:
      image !== undefined && image.length > 0 ? absolute(image) : undefined,
    isAccessibleForFree: product.tier === "free",
    license: `https://spdx.org/licenses/${product.license}.html`,
    name: product.name,
    offers:
      release !== undefined || unavailable
        ? {
            "@type": "Offer",
            availability: "https://schema.org/InStock",
            price: product.tier === "free" ? "0" : String(product.price),
            priceCurrency: STUDIO.store.currency,
            url,
          }
        : undefined,
    operatingSystem: Object.values(PLATFORMS).join(", "),
    publisher,
    sameAs: `${STUDIO.repository}/tree/main/products/${product.slug}`,
    softwareVersion: release?.version,
    url,
  };
};

export interface VideoChapter {
  readonly seconds: number;
  readonly title: string;
}

export interface VideoJsonLdInput {
  readonly chapters?: readonly VideoChapter[] | undefined;
  readonly contentUrl: string;
  readonly description: string;
  readonly durationSeconds: number;
  readonly name: string;
  readonly pageUrl?: string | undefined;
  readonly thumbnailUrl: string;
  readonly uploadDate: string;
}

export const videoJsonLd = ({
  chapters,
  contentUrl,
  description,
  durationSeconds,
  name,
  pageUrl,
  thumbnailUrl,
  uploadDate,
}: VideoJsonLdInput): Record<string, unknown> => {
  const page = nonEmpty(pageUrl);
  const wholeDuration = Math.max(0, Math.round(durationSeconds));
  const clips =
    chapters !== undefined && chapters.length > 0 && page !== undefined
      ? chapters.map((chapter, index) => {
          const next = chapters[index + 1];
          const endOffset =
            next === undefined
              ? Math.max(chapter.seconds, wholeDuration)
              : next.seconds;
          return {
            "@type": "Clip",
            endOffset,
            name: chapter.title,
            startOffset: chapter.seconds,
            url: absolute(`${page}#t=${chapter.seconds}`),
          };
        })
      : undefined;
  return {
    "@context": "https://schema.org",
    "@type": "VideoObject",
    contentUrl: absolute(contentUrl),
    description,
    duration: isoDuration(durationSeconds),
    ...(clips === undefined ? {} : { hasPart: clips }),
    inLanguage: "en",
    name,
    publisher,
    thumbnailUrl: absolute(thumbnailUrl),
    uploadDate,
    ...(page === undefined ? {} : { url: absolute(page) }),
  };
};

export interface BreadcrumbItem {
  readonly name: string;
  readonly path: string;
}

export const breadcrumbTrailJsonLd = (
  items: readonly BreadcrumbItem[]
): Record<string, unknown> => ({
  "@context": "https://schema.org",
  "@type": "BreadcrumbList",
  itemListElement: items.map(({ name, path }, index) => ({
    "@type": "ListItem",
    item: absolute(path),
    name,
    position: index + 1,
  })),
});

export const breadcrumbJsonLd = (
  product: Pick<Product, "name" | "slug">
): Record<string, unknown> =>
  breadcrumbTrailJsonLd([
    { name: "Home", path: "/" },
    { name: "Plugins", path: "/plugins" },
    { name: product.name, path: pluginPath(product.slug) },
  ]);

export const catalogueJsonLd = (
  products: readonly Product[]
): Record<string, unknown> => ({
  "@context": "https://schema.org",
  "@type": "ItemList",
  itemListElement: products.map((product, index) => ({
    "@type": "ListItem",
    name: product.name,
    position: index + 1,
    url: absolute(pluginPath(product.slug)),
  })),
  name: `${STUDIO.publisher} plugins`,
});

// Inline JSON-LD must not close its <script>: escape "<" (Next.js's own guidance).
export const serializeJsonLd = (data: unknown): string =>
  JSON.stringify(data).replaceAll("<", String.raw`\u003c`);
