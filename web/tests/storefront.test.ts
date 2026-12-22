import assert from "node:assert/strict";
import { test } from "node:test";

import {
  FAMILIES,
  isProductSlug,
  PRODUCTS,
  RELEASED_PRODUCTS,
  SHELVES,
} from "../lib/catalog.ts";
import type { ProductSlug } from "../lib/catalog.ts";
import type { ProductRelease } from "../lib/releases.ts";
import {
  FEATURED,
  featuredOn,
  NEW_DAYS,
  NEW_LIMIT,
  newLaunches,
  spotlightList,
  STOCKED_SHELVES,
} from "../lib/storefront.ts";

const DAY_MS = 86_400_000;
// A Saturday: the featured week turns over on Thursdays, so the days either side share its week.
const NOW = new Date("2027-03-20T15:00:00Z");

const daysAgo = (days: number): string =>
  new Date(NOW.getTime() - days * DAY_MS).toISOString().slice(0, 10);

const launched = (
  product: ProductSlug,
  first: number,
  latest = first
): ProductRelease => ({
  date: daysAgo(latest),
  downloads: [],
  firstDate: daysAgo(first),
  product,
  url: "",
  version: "1.0.0",
});

const slugs = (releases: readonly ProductRelease[]): ProductSlug[] =>
  releases.map((release) => release.product);

void test("every plug-in stands on one shelf of its own family, the newest in the catalogue first", () => {
  const families = new Set(FAMILIES.map((family) => family.id));
  for (const { shelf, products } of STOCKED_SHELVES) {
    assert.ok(families.has(shelf.family), `${shelf.id} names no family`);
    assert.ok(
      products.length > 0,
      `No plug-in stands on the ${shelf.label} shelf: give one that shelf in SHELF (lib/catalog.ts), or remove it from SHELVES`
    );
    for (const product of products) {
      assert.equal(
        product.family,
        shelf.family,
        `${product.slug} is on ${shelf.label} but not in its family`
      );
    }
    const order = products.map((product) => PRODUCTS.indexOf(product));
    assert.deepEqual(
      order,
      order.toSorted((a, b) => b - a),
      `${shelf.label} must list its newest plug-in first`
    );
  }
  for (const shelf of SHELVES) {
    assert.ok(
      RELEASED_PRODUCTS.some((product) => product.shelf === shelf.id),
      `No plug-in stands on the ${shelf.label} shelf: give one that shelf in SHELF (lib/catalog.ts), or remove it from SHELVES`
    );
  }
  // The page shows a shelf only while it lists a plug-in on it.
  assert.deepEqual(
    STOCKED_SHELVES.map(({ shelf }) => shelf.id),
    SHELVES.filter((shelf) =>
      PRODUCTS.some((product) => product.shelf === shelf.id)
    ).map((shelf) => shelf.id)
  );
  assert.deepEqual(
    STOCKED_SHELVES.flatMap(({ products }) =>
      products.map((product) => product.slug)
    ).toSorted(),
    PRODUCTS.map((product) => product.slug).toSorted(),
    "the shelves hold every plug-in once"
  );
  // A family's shelves stand together, in the order of the Show chips.
  const shelfFamilies = SHELVES.map((shelf) => shelf.family);
  assert.deepEqual(
    shelfFamilies.filter(
      (family, index) => family !== shelfFamilies[index - 1]
    ),
    FAMILIES.map((family) => family.id)
  );
});

void test("New is the latest launches inside the window, newest first, and never more than the limit", () => {
  const releases = [
    launched("hba-2x9", NEW_DAYS + 1),
    launched("nitride", 20),
    launched("vitrelith", 3),
    launched("kymogram", 3),
    launched("lumenverb", NEW_DAYS),
    launched("kick-stencil", 400, 1),
    { ...launched("backplane", 0), firstDate: "" },
  ];
  // Vitrelith and Kymogram launched the same day: the later in the catalogue leads.
  assert.deepEqual(slugs(newLaunches(releases, NOW)), [
    "vitrelith",
    "kymogram",
    "nitride",
  ]);
  assert.equal(NEW_LIMIT, 3);
  assert.deepEqual(
    slugs(newLaunches(releases.slice(0, 1), NOW)),
    [],
    "a launch past the window is not new, however recently it was updated"
  );
  assert.deepEqual(slugs(newLaunches([launched("lumenverb", NEW_DAYS)], NOW)), [
    "lumenverb",
  ]);
});

void test("the spotlight lists the new launches, and the latest updates once none is new", () => {
  const fresh = spotlightList(
    [launched("hba-2x9", 300, 2), launched("nitride", 5)],
    NOW
  );
  assert.equal(fresh.kind, "new");
  assert.equal(fresh.title, "New");
  assert.deepEqual(slugs(fresh.releases), ["nitride"]);

  const settled = spotlightList(
    [
      launched("hba-2x9", 300, 9),
      launched("nitride", 200, 2),
      launched("kick-stencil", 400, 30),
      launched("backplane", 500, 4),
    ],
    NOW
  );
  assert.equal(settled.kind, "updated");
  assert.equal(settled.title, "Just updated");
  assert.deepEqual(slugs(settled.releases), [
    "nitride",
    "backplane",
    "hba-2x9",
  ]);

  // A release GitHub gave no date for is never listed: the list prints each row's date.
  assert.deepEqual(
    spotlightList([{ ...launched("hba-2x9", 300), date: "" }], NOW).releases,
    []
  );
  assert.deepEqual(spotlightList([], NOW).releases, []);
});

void test("the featured plug-ins take a week each in turn and pass over what the list already shows", () => {
  assert.equal(new Set(FEATURED).size, FEATURED.length, "FEATURED repeats one");
  // Only those the site lists take a turn.
  const picks = FEATURED.filter((slug) => isProductSlug(slug));
  assert.ok(picks.length > 0, "no featured plug-in is listed");

  const week = (index: number): Date =>
    new Date(NOW.getTime() + index * 7 * DAY_MS);
  const turns = picks.map((_, index) => featuredOn(week(index)));
  assert.deepEqual(
    new Set(turns),
    new Set<ProductSlug | undefined>(picks),
    "each has one week in a round"
  );
  assert.equal(featuredOn(week(picks.length)), turns[0]);
  for (const days of [-1, 1]) {
    assert.equal(
      featuredOn(new Date(NOW.getTime() + days * DAY_MS)),
      turns[0],
      "the pick holds through its week"
    );
  }

  for (let index = 0; index < picks.length; index += 1) {
    const listed = picks.filter((slug) => slug !== picks[0]);
    assert.equal(featuredOn(week(index), listed), picks[0]);
  }
  assert.equal(featuredOn(NOW, picks), undefined);
});
