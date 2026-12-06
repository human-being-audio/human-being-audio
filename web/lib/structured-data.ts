// schema.org JSON-LD for the catalogue and each plug-in page: what search engines show as the
// product's name, price, platforms and version. Built from the same data the pages render.
import { PLATFORMS, STUDIO } from "./catalog.ts";
import type { Product } from "./catalog.ts";
import type { ProductRelease } from "./releases.ts";

const absolute = (path: string): string => new URL(path, STUDIO.website).href;
export const pluginPath = (slug: string): string => `/plugins/${slug}`;

const publisher = {
  "@type": "Organization",
  name: STUDIO.publisher,
  url: STUDIO.website,
} as const;

// `price` is the catalogue price (studio.json), whether or not this deployment's store is open:
// free plug-ins offer at 0, paid ones at their price.
export const productJsonLd = (
  product: Product,
  release: ProductRelease | undefined,
  image: string | undefined
): Record<string, unknown> => {
  const url = absolute(pluginPath(product.slug));
  return {
    "@context": "https://schema.org",
    "@type": "SoftwareApplication",
    applicationCategory: "MultimediaApplication",
    applicationSubCategory: product.kind,
    datePublished:
      release !== undefined && release.date.length > 0
        ? release.date
        : undefined,
    description: product.tagline,
    image:
      image !== undefined && image.length > 0 ? absolute(image) : undefined,
    isAccessibleForFree: product.tier === "free",
    license: `https://spdx.org/licenses/${product.license}.html`,
    name: product.name,
    offers: {
      "@type": "Offer",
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
