import type { Product, ProductSlug } from "./catalog.ts";
import { productUrlSlug } from "./catalog.ts";
import { formerSlugs } from "./former-names.ts";

export interface PageRedirect {
  destination: string;
  permanent: boolean;
  source: string;
}

const PAGES = ["", "/manual", "/changelog"];
const CODENAME_PAGES = ["", "/manual", "/changelog", "/share-card.png"];

// Every address slug a product has had other than the one its pages are at.
const oldSlugs = (slug: string, urlSlug: string): string[] =>
  [slug, ...formerSlugs(slug)].filter((old) => old !== urlSlug);

// Permanent redirects from a product's slug and its former ones (e.g. /plugins/datum,
// /plugins/remanence) to its canonical brand-name URL (/plugins/kick-stencil, /plugins/sendust).
// Preserves shipped binaries' About-screen manual/changelog links (cmake/Product.h.in) and
// existing backlinks.
export const codenameRedirects = (
  products: readonly Pick<Product, "slug" | "urlSlug">[],
  lessons: readonly { readonly slug: ProductSlug }[] = []
): PageRedirect[] => [
  ...products.flatMap(({ slug, urlSlug }) =>
    oldSlugs(slug, urlSlug).flatMap((old) =>
      CODENAME_PAGES.map((page) => ({
        destination: `/plugins/${urlSlug}${page}`,
        permanent: true,
        source: `/plugins/${old}${page}`,
      }))
    )
  ),
  ...lessons.flatMap(({ slug }) => {
    const urlSlug = productUrlSlug(slug);
    return oldSlugs(slug, urlSlug).flatMap((old) =>
      ["", "/share-card.png"].map((suffix) => ({
        destination: `/learn/${urlSlug}${suffix}`,
        permanent: true,
        source: `/learn/${old}${suffix}`,
      }))
    );
  }),
];

// Where the product pages of a slug the site doesn't list lead. A retired product's never come
// back, so browsers may remember where they went. An experiment's plug-in links its manual and
// changelog at these addresses too (cmake/Product.h.in), and gets the pages themselves once it
// is released, so its redirects are temporary.
export const unlistedRedirects = (
  products: Readonly<Record<string, object>>,
  archive: Readonly<Record<string, object>>
): PageRedirect[] => [
  ...Object.keys(archive).flatMap((slug) =>
    PAGES.map((page) => ({
      destination: `/archive#${slug}`,
      permanent: true,
      source: `/plugins/${slug}${page}`,
    }))
  ),
  ...Object.entries(products)
    .filter(
      ([, product]) => "stage" in product && product.stage === "experiment"
    )
    .flatMap(([slug]) =>
      PAGES.map((page) => ({
        destination: `/lab#${slug}`,
        permanent: false,
        source: `/plugins/${slug}${page}`,
      }))
    ),
];
