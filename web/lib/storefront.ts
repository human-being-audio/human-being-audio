// How the home page arranges the catalogue: its shelves, which launches are new and whose turn it
// is in the spotlight. Nothing here is set by hand per release: a launch is new by its first
// release's date, and the featured plug-in changes by the week.
import type { Product, ProductSlug, Shelf } from "./catalog.ts";
import { isProductSlug, PRODUCT_SLUGS, PRODUCTS, SHELVES } from "./catalog.ts";
import type { ProductRelease } from "./releases.ts";

const DAY_MS = 86_400_000;

// New is the latest few launches, each for this long: a month that launches ten plug-ins still
// flags only the newest, and a flag never outlives its welcome.
export const NEW_DAYS = 45;
export const NEW_LIMIT = 3;

// The plug-ins that take turns as the spotlight's featured one, a week each, in this order.
export const FEATURED: readonly ProductSlug[] = [
  "valence",
  "tract-form",
  "cutline",
  "lumenverb",
  "halide",
  "remanence",
];

export interface StockedShelf {
  shelf: Shelf;
  products: Product[];
}

// Every shelf the site has a plug-in for, with its plug-ins, the newest in the catalogue first:
// studio.json lists products in the order they joined it.
export const STOCKED_SHELVES: readonly StockedShelf[] = SHELVES.map(
  (shelf) => ({
    products: PRODUCTS.filter(
      (product) => product.shelf === shelf.id
    ).toReversed(),
    shelf,
  })
).filter(({ products }) => products.length > 0);

// Whole days from a release's date (YYYY-MM-DD, UTC) to now; NaN when the date is unknown.
const daysSince = (day: string, now: Date): number =>
  Math.floor((now.getTime() - Date.parse(`${day}T00:00:00Z`)) / DAY_MS);

const isDated = (day: string): boolean => !Number.isNaN(Date.parse(day));

const catalogueOrder = (slug: ProductSlug): number =>
  PRODUCT_SLUGS.indexOf(slug);

// Latest first by the date `pick` reads; on the same day, the later in the catalogue first.
const latestFirst = (
  releases: readonly ProductRelease[],
  pick: (release: ProductRelease) => string
): ProductRelease[] =>
  releases.toSorted(
    (a, b) =>
      pick(b).localeCompare(pick(a)) ||
      catalogueOrder(b.product) - catalogueOrder(a.product)
  );

// The launches that are new on that day, newest first: the catalogue flags them and the spotlight
// lists them.
export const newLaunches = (
  releases: readonly ProductRelease[],
  now: Date
): ProductRelease[] =>
  latestFirst(
    releases.filter(({ firstDate }) => daysSince(firstDate, now) <= NEW_DAYS),
    ({ firstDate }) => firstDate
  ).slice(0, NEW_LIMIT);

export interface SpotlightList {
  kind: "new" | "updated";
  title: string;
  releases: ProductRelease[];
}

// The spotlight's list: the newest launches while any is new, else the latest updates, so it never
// stands empty between launches.
export const spotlightList = (
  releases: readonly ProductRelease[],
  now: Date
): SpotlightList => {
  const launches = newLaunches(releases, now);
  if (launches.length > 0) {
    return { kind: "new", releases: launches, title: "New" };
  }
  return {
    kind: "updated",
    releases: latestFirst(
      releases.filter(({ date }) => isDated(date)),
      ({ date }) => date
    ).slice(0, NEW_LIMIT),
    title: "Just updated",
  };
};

// Whose week it is: FEATURED in turn, passing over any the list beside it already shows and any the
// site doesn't list.
export const featuredOn = (
  now: Date,
  listed: readonly ProductSlug[] = []
): ProductSlug | undefined => {
  const picks = FEATURED.filter(
    (slug) => isProductSlug(slug) && !listed.includes(slug)
  );
  if (picks.length === 0) {
    return undefined;
  }
  const week = Math.floor(now.getTime() / (7 * DAY_MS));
  return picks[week % picks.length];
};
