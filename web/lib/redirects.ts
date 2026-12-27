export interface PageRedirect {
  destination: string;
  permanent: boolean;
  source: string;
}

const PAGES = ["", "/manual", "/changelog"];

// Where the product pages of a slug the site doesn't list lead. A retired product's never come
// back, so browsers may remember where they went. An experiment's plug-in links its manual and
// changelog at these addresses too (cmake/Product.cpp.in), and gets the pages themselves once it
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
