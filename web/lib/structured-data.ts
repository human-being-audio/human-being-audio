// schema.org JSON-LD for the catalogue and each plug-in page: what search engines show as the
// product's name, price, platforms and version. Built from the same data the pages render.
import { PLATFORMS, STUDIO, studioProfiles } from "./catalog.ts";
import type { Product, StudioProfiles } from "./catalog.ts";
import type { ProductRelease } from "./releases.ts";

const absolute = (path: string): string => new URL(path, STUDIO.website).href;
export const pluginPath = (slug: string): string => `/plugins/${slug}`;

const logo = {
  "@type": "ImageObject",
  height: 192,
  url: absolute("/logo.png"),
  width: 192,
} as const;

export const organizationSameAs = (
  profiles: StudioProfiles = STUDIO
): string[] => [
  STUDIO.repository,
  ...studioProfiles(profiles).map(({ href }) => href),
];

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

// `price` is the catalogue price (studio.json), whether or not this deployment's store is open:
// free plug-ins offer at 0, paid ones at their price. Ratings are intentionally omitted until real
// user reviews exist.
export const productJsonLd = (
  product: Product,
  release: ProductRelease | undefined,
  image: string | undefined
): Record<string, unknown> => {
  const url = absolute(pluginPath(product.slug));
  const modified = nonEmpty(release?.date);
  const firstPublished = nonEmpty(release?.firstDate) ?? modified;
  return {
    "@context": "https://schema.org",
    "@type": "SoftwareApplication",
    applicationCategory: "MultimediaApplication",
    applicationSubCategory: product.kind,
    dateModified: modified,
    datePublished: firstPublished,
    description: product.tagline,
    image:
      image !== undefined && image.length > 0 ? absolute(image) : undefined,
    isAccessibleForFree: product.tier === "free",
    license: `https://spdx.org/licenses/${product.license}.html`,
    name: product.name,
    offers: {
      "@type": "Offer",
      availability:
        release === undefined
          ? "https://schema.org/PreOrder"
          : "https://schema.org/InStock",
      price: product.tier === "free" ? "0" : String(product.price),
      priceCurrency: STUDIO.store.currency,
      url,
    },
    operatingSystem: Object.values(PLATFORMS).join(", "),
    publisher,
    sameAs: `${STUDIO.repository}/tree/main/products/${product.slug}`,
    softwareVersion: release?.version,
    url,
  };
};

export const breadcrumbJsonLd = (
  product: Pick<Product, "name" | "slug">
): Record<string, unknown> => ({
  "@context": "https://schema.org",
  "@type": "BreadcrumbList",
  itemListElement: [
    {
      "@type": "ListItem",
      item: absolute("/#plugins"),
      name: "Plugins",
      position: 1,
    },
    {
      "@type": "ListItem",
      item: absolute(pluginPath(product.slug)),
      name: product.name,
      position: 2,
    },
  ],
});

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
