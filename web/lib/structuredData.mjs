// schema.org JSON-LD for the catalogue and each plug-in page: what search engines show as the
// product's name, price, platforms and version. Built from the same data the pages render.
import { PLATFORMS, STUDIO } from "./catalog.mjs";

const absolute = (path) => new URL(path, STUDIO.website).href;
export const pluginPath = (slug) => `/plugins/${slug}`;

const publisher = { "@type": "Organization", name: STUDIO.publisher, url: STUDIO.website };

// `price` is the catalogue price (studio.json), whether or not this deployment's store is open:
// free plug-ins offer at 0, paid ones at their price.
export function productJsonLd(product, release, image) {
  const url = absolute(pluginPath(product.slug));
  return {
    "@context": "https://schema.org",
    "@type": "SoftwareApplication",
    name: product.name,
    description: product.tagline,
    url,
    image: image && absolute(image),
    applicationCategory: "MultimediaApplication",
    applicationSubCategory: product.kind,
    operatingSystem: Object.values(PLATFORMS).join(", "),
    softwareVersion: release?.version,
    datePublished: release?.date || undefined,
    license: `https://spdx.org/licenses/${product.license}.html`,
    isAccessibleForFree: product.tier === "free",
    offers: {
      "@type": "Offer",
      price: product.tier === "free" ? "0" : String(product.price),
      priceCurrency: STUDIO.store.currency,
      url,
    },
    publisher,
    sameAs: `${STUDIO.repository}/tree/main/products/${product.slug}`,
  };
}

export function breadcrumbJsonLd(product) {
  return {
    "@context": "https://schema.org",
    "@type": "BreadcrumbList",
    itemListElement: [
      { "@type": "ListItem", position: 1, name: "Plugins", item: absolute("/#plugins") },
      { "@type": "ListItem", position: 2, name: product.name, item: absolute(pluginPath(product.slug)) },
    ],
  };
}

export function catalogueJsonLd(products) {
  return {
    "@context": "https://schema.org",
    "@type": "ItemList",
    name: `${STUDIO.publisher} plugins`,
    itemListElement: products.map((product, index) => ({
      "@type": "ListItem",
      position: index + 1,
      name: product.name,
      url: absolute(pluginPath(product.slug)),
    })),
  };
}

// Inline JSON-LD must not close its <script>: escape "<" (Next.js's own guidance).
export const serializeJsonLd = (data) => JSON.stringify(data).replace(/</g, "\\u003c");
