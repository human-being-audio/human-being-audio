import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { test } from "node:test";

import { Layer } from "effect";
import { FetchHttpClient } from "effect/http";

import { LISTED_COURSE } from "../lib/blind-corner.ts";
import {
  isProductSlug,
  listedSlugs,
  PRODUCT_SLUGS,
  PRODUCTS,
  PRODUCTS_BY_SLUG,
  RELEASED_SLUGS,
  STUDIO,
} from "../lib/catalog.ts";
import type { ProductSlug } from "../lib/catalog.ts";
import { LISTED_GUIDE } from "../lib/guide.ts";
import { LISTED_LESSONS } from "../lib/lessons.ts";
import { listsTier, PAID_PRODUCTS_LISTED } from "../lib/listing.ts";
import { buildSitemap } from "../lib/sitemap.ts";
import { OFFERED } from "../lib/store-status.ts";
import {
  BUNDLE,
  isOffered,
  PAID_SLUGS,
  parseSelection,
  productOffer,
  sellsHere,
  storeKey,
} from "../lib/store.ts";
import type { Sales } from "../lib/store.ts";
import { FEATURED, featuredOn, STOCKED_SHELVES } from "../lib/storefront.ts";
import { lessonPath, pluginPath } from "../lib/structured-data.ts";
import { analyticsWith } from "../server/analytics.ts";
import { startCheckout } from "../server/checkout.ts";
import { PolarLive } from "../server/polar.ts";
import { storeStatus } from "../server/store-status.ts";
import { environment, fakeFetch, runWith } from "./effect.ts";

// npm test runs this file twice: as lib/listing.ts is set, and with paid plug-ins listed
// (tests/paid-listed.ts). Each test holds in both.

const isPaid = (slug: ProductSlug): boolean =>
  STUDIO.products[slug].tier === "paid";
const HIDDEN = RELEASED_SLUGS.filter((slug) => !PRODUCT_SLUGS.includes(slug));

void test("lib/listing.ts holds the switch in the one line factory/catalog.py reads", () => {
  const source = readFileSync(
    new URL("../lib/listing.ts", import.meta.url),
    "utf-8"
  );
  assert.equal(
    source.match(
      /^export const PAID_PRODUCTS_LISTED: boolean = (?:true|false);$/gmu
    )?.length,
    1,
    "write the switch as `export const PAID_PRODUCTS_LISTED: boolean = true;` or `= false;`, once: factory/catalog.py reads that line, so the store watch and the release scripts follow the site"
  );
  assert.equal(listsTier("free", false), true);
  assert.equal(listsTier("paid", false), false);
  assert.equal(listsTier("paid", true), true);
});

void test("the site lists every released free plug-in, and a paid one only while the switch is on", () => {
  for (const slug of RELEASED_SLUGS) {
    assert.equal(
      isProductSlug(slug),
      !isPaid(slug) || PAID_PRODUCTS_LISTED,
      slug
    );
  }
  assert.deepEqual(listedSlugs(true), RELEASED_SLUGS);
  assert.deepEqual(
    listedSlugs(false),
    RELEASED_SLUGS.filter((slug) => !isPaid(slug))
  );
  assert.deepEqual(PRODUCT_SLUGS, listedSlugs(PAID_PRODUCTS_LISTED));
  assert.deepEqual(
    PRODUCTS.map(({ slug }) => slug),
    PRODUCT_SLUGS
  );
  assert.deepEqual(
    HIDDEN,
    PAID_PRODUCTS_LISTED ? [] : RELEASED_SLUGS.filter(isPaid)
  );
  // The pages a hidden plug-in had are built for no slug the site doesn't list.
  for (const route of [
    "plugins/[slug]/page.tsx",
    "plugins/[slug]/manual/page.tsx",
    "plugins/[slug]/changelog/page.tsx",
    "plugins/[slug]/share-card.png/route.ts",
  ]) {
    const source = readFileSync(
      new URL(`../app/${route}`, import.meta.url),
      "utf-8"
    );
    assert.match(
      source,
      /export const dynamicParams = false;/u,
      `app/${route} must build only the plug-ins the site lists (dynamicParams = false)`
    );
    assert.match(
      source,
      /PRODUCT_SLUGS\.map\(/u,
      `app/${route} must take its params from PRODUCT_SLUGS, the plug-ins the site lists`
    );
  }
  for (const [route, list] of [
    ["learn/[slug]/share-card.png/route.ts", "LISTED_LESSONS"],
    ["learn/blind-corner/[part]/share-card.png/route.ts", "LISTED_COURSE"],
  ] as const) {
    const source = readFileSync(
      new URL(`../app/${route}`, import.meta.url),
      "utf-8"
    );
    assert.match(
      source,
      /export const dynamicParams = false;/u,
      `app/${route} must build only listed guides (dynamicParams = false)`
    );
    assert.match(
      source,
      new RegExp(`${list}\\.map\\(`, "u"),
      `app/${route} must take its params from ${list}`
    );
  }
});

void test("Support quotes a price or a credit only while paid plug-ins are listed", () => {
  const source = readFileSync(
    new URL("../app/support/page.tsx", import.meta.url),
    "utf-8"
  );
  const always = source
    .slice(source.indexOf("const SupportPage"))
    .replaceAll(
      /^(?<indent> *)\{PAID_PRODUCTS_LISTED && \(\n.*?^\k<indent>\)\}$/gmsu,
      ""
    );
  assert.doesNotMatch(
    always,
    /INTRO_PRICE|PRICE_PROMISE|CREDIT_DAYS|formatPrice/u,
    "app/support/page.tsx: put what only a listed paid plug-in has inside {PAID_PRODUCTS_LISTED && (…)}, as the FAQ does"
  );
});

void test("nothing the site shows leads to a plug-in it doesn't list", () => {
  const paths = buildSitemap([]).map(({ url }) => new URL(url).pathname);
  for (const slug of HIDDEN) {
    assert.ok(
      !paths.some(
        (path) =>
          path.startsWith(`/plugins/${slug}`) ||
          path.startsWith(pluginPath(slug)) ||
          path === `/learn/${slug}` ||
          path === lessonPath(slug)
      ),
      `the sitemap lists ${slug}, which the site doesn't`
    );
  }
  const shown = new Map<string, readonly ProductSlug[]>([
    [
      "the shelves",
      STOCKED_SHELVES.flatMap(({ products }) =>
        products.map(({ slug }) => slug)
      ),
    ],
    [
      "the home page's guide",
      LISTED_GUIDE.flatMap(({ picks }) => picks.map(({ slug }) => slug)),
    ],
    ["the field guides", LISTED_LESSONS.map(({ slug }) => slug)],
    ["Blind Corner", LISTED_COURSE.flatMap(({ products }) => products)],
    [
      "the featured slot",
      FEATURED.map((_, week) =>
        featuredOn(new Date(Date.UTC(2027, 0, 7 + week * 7)))
      ).filter((slug) => slug !== undefined),
    ],
  ]);
  for (const [where, slugs] of shown) {
    for (const slug of slugs) {
      assert.ok(
        isProductSlug(slug),
        `${where} shows ${slug}, which the site doesn't list`
      );
    }
  }
  assert.ok(
    LISTED_GUIDE.length > 0 && LISTED_LESSONS.length > 0,
    "the home page's guide and the field guides each keep a free plug-in"
  );
});

void test("the store sells, and asks Polar about, only paid plug-ins the site lists", async () => {
  assert.deepEqual(
    PAID_SLUGS,
    RELEASED_SLUGS.filter((slug) => isPaid(slug) && isProductSlug(slug))
  );
  assert.equal(isOffered(BUNDLE), PAID_SLUGS.length > 0);
  const everything: Sales = {
    productIds: Object.fromEntries(
      [...RELEASED_SLUGS, BUNDLE].map((item) => [storeKey(item), "prod-1"])
    ),
    token: true,
  };
  for (const slug of HIDDEN) {
    assert.equal(isOffered(slug), false, slug);
    assert.equal(sellsHere(slug, everything), false, slug);
    assert.equal(
      productOffer(PRODUCTS_BY_SLUG[slug], everything).buy,
      null,
      slug
    );
    assert.equal(
      parseSelection(new URLSearchParams({ item: slug })),
      null,
      slug
    );
    assert.ok(!OFFERED.includes(storeKey(slug)), slug);
  }
  if (!isOffered(BUNDLE)) {
    assert.equal(parseSelection(new URLSearchParams({ item: BUNDLE })), null);
    assert.deepEqual(OFFERED, []);
  }

  // A Polar with nothing in it: the store status's one read, if there is one, finds no product.
  const polar = fakeFetch(() =>
    Response.json({ items: [], pagination: { max_page: 1, total_count: 0 } })
  );
  const layer = Layer.mergeAll(
    PolarLive,
    analyticsWith(async () => {
      await Promise.resolve();
    })
  ).pipe(
    Layer.provideMerge(
      Layer.mergeAll(
        FetchHttpClient.layer,
        polar.layer,
        environment({
          POLAR_ACCESS_TOKEN: "polar_oat_test",
          POLAR_PRODUCT_IDS: JSON.stringify(everything.productIds),
        })
      )
    )
  );
  const unsold = [...HIDDEN, ...(isOffered(BUNDLE) ? [] : [BUNDLE])];
  const statuses = await Promise.all(
    unsold.map(async (item) => {
      const response = await runWith(
        layer,
        startCheckout(
          new Request(`https://example.test/api/checkout?item=${item}`)
        )
      );
      return [item, response.status] as const;
    })
  );
  for (const [item, status] of statuses) {
    assert.equal(status, 404, `/api/checkout sells ${item}`);
  }
  const report = await runWith(layer, storeStatus());
  assert.deepEqual(Object.keys(report.items), OFFERED);
  assert.equal(
    polar.calls.length,
    OFFERED.length > 0 ? 1 : 0,
    "a checkout of a plug-in the site doesn't list, or a store status with nothing offered, asked Polar"
  );
});
