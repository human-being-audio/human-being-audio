import assert from "node:assert/strict";
import { test } from "node:test";
import { PRODUCT_SLUGS, STUDIO } from "../lib/catalog.mjs";
import { createCheckout, storeUnavailable } from "../lib/checkout.mjs";
import {
  BUNDLE,
  EDITION,
  EDITION_SLUGS,
  PAID_SLUGS,
  checkoutHref,
  isStoreDownload,
  nameOf,
  parseSelection,
  polarApi,
  polarProductIds,
  sellsHere,
  storeKey,
} from "../lib/store.mjs";

const free = PRODUCT_SLUGS.filter((slug) => STUDIO.products[slug].tier === "free");

test("studio.json splits the catalogue into a free tier and priced paid products", () => {
  assert.ok(free.length > 0 && PAID_SLUGS.length > 0);
  assert.equal(free.length + PAID_SLUGS.length, PRODUCT_SLUGS.length);
  for (const slug of PAID_SLUGS) assert.ok(STUDIO.products[slug].price > 0, slug);
  assert.ok(STUDIO.store.bundle.price > 0);
});

test("every paid plugin names the first All Plugins edition that includes it", () => {
  assert.ok(Number.isInteger(EDITION) && EDITION >= 2027);
  for (const slug of PAID_SLUGS) assert.ok(Number.isInteger(STUDIO.products[slug].firstEdition), slug);
  for (const slug of free) assert.equal(STUDIO.products[slug].firstEdition, undefined, slug);
  assert.ok(EDITION_SLUGS.length > 0);
  for (const slug of PAID_SLUGS) {
    assert.equal(EDITION_SLUGS.includes(slug), STUDIO.products[slug].firstEdition <= EDITION, slug);
  }
});

test("the bundle sells as the edition on sale, keyed by its year", () => {
  assert.equal(storeKey(BUNDLE), "edition-" + EDITION);
  assert.equal(nameOf(BUNDLE), STUDIO.store.bundle.name + " " + EDITION);
  for (const slug of PAID_SLUGS) assert.equal(storeKey(slug), slug);
});

test("only a paid product's macOS and Windows installers come from the store", () => {
  for (const slug of PRODUCT_SLUGS) {
    const paid = STUDIO.products[slug].tier === "paid";
    assert.equal(isStoreDownload(slug, "macos"), paid, slug);
    assert.equal(isStoreDownload(slug, "windows"), paid, slug);
    assert.equal(isStoreDownload(slug, "linux"), false, slug);
  }
});

test("a Buy link names one paid product or the bundle, and nothing else is sold", () => {
  const read = (href) => parseSelection(new URL(href, STUDIO.website).searchParams);
  for (const key of [...PAID_SLUGS, BUNDLE]) assert.equal(read(checkoutHref(key)), key);
  assert.equal(read("/api/checkout?item=" + free[0]), null);
  assert.equal(read("/api/checkout?item=nope"), null);
  assert.equal(read("/api/checkout"), null);
});

test("store configuration defaults to the sandbox and tolerates a bad product map", () => {
  assert.equal(polarApi({}), "https://sandbox-api.polar.sh/v1");
  assert.equal(polarApi({ POLAR_SERVER: "production" }), "https://api.polar.sh/v1");
  assert.deepEqual(polarProductIds({ POLAR_PRODUCT_IDS: "{not json" }), {});
  assert.deepEqual(polarProductIds({ POLAR_PRODUCT_IDS: '{"edition-2027":"p1"}' }), { "edition-2027": "p1" });
});

test("a deployment sells only what its store has a product and a token for", () => {
  const paid = PAID_SLUGS[0];
  const ids = JSON.stringify({ [paid]: "p1", [storeKey(BUNDLE)]: "p2" });
  assert.equal(sellsHere(paid, {}), false);
  assert.equal(sellsHere(paid, { POLAR_PRODUCT_IDS: ids }), false);
  assert.equal(sellsHere(paid, { POLAR_ACCESS_TOKEN: "t" }), false);
  assert.equal(sellsHere(paid, { POLAR_ACCESS_TOKEN: "t", POLAR_PRODUCT_IDS: ids }), true);
  assert.equal(sellsHere(BUNDLE, { POLAR_ACCESS_TOKEN: "t", POLAR_PRODUCT_IDS: ids }), true);
  assert.equal(sellsHere(PAID_SLUGS[1], { POLAR_ACCESS_TOKEN: "t", POLAR_PRODUCT_IDS: ids }), false);
  assert.equal(sellsHere(BUNDLE, { POLAR_ACCESS_TOKEN: "t", POLAR_PRODUCT_IDS: "{not json" }), false);
});

test("a checkout is one product, versioned, and returns Polar's hosted URL", async () => {
  let seen;
  const checkout = await createCheckout(
    { productId: "prod-1", item: BUNDLE, origin: "https://example.test" },
    { POLAR_ACCESS_TOKEN: "polar_oat_test" },
    async (url, init) => {
      seen = { url, init, body: JSON.parse(init.body) };
      return Response.json({ id: "c1", url: "https://sandbox.polar.sh/checkout/c1" }, { status: 201 });
    },
  );
  assert.equal(checkout.url, "https://sandbox.polar.sh/checkout/c1");
  assert.equal(seen.url, "https://sandbox-api.polar.sh/v1/checkouts/");
  assert.equal(seen.init.headers.Authorization, "Bearer polar_oat_test");
  assert.equal(seen.init.headers["Polar-Version"], "2026-10");
  assert.deepEqual(seen.body.products, ["prod-1"]);
  assert.equal(seen.body.success_url, "https://example.test/thanks?checkout_id={CHECKOUT_ID}");
  assert.deepEqual(seen.body.metadata, { item: BUNDLE });
});

test("a refused or malformed checkout is an error, never a redirect", async () => {
  const args = [{ productId: "p", item: BUNDLE, origin: "https://example.test" }, { POLAR_ACCESS_TOKEN: "t" }];
  await assert.rejects(createCheckout(...args, async () => new Response("no", { status: 422 })), /422/);
  await assert.rejects(createCheckout(...args, async () => Response.json({ url: "http://insecure" })), /no URL/);
});

test("when the store can't take an order the buyer gets an answer, not a crash", async () => {
  const response = storeUnavailable(PAID_SLUGS[0]);
  assert.ok(response instanceof Response);
  assert.equal(response.status, 503);
  assert.equal(response.headers.get("Retry-After"), "300");
  const text = await response.text();
  assert.match(text, new RegExp(STUDIO.products[PAID_SLUGS[0]].name));
  assert.match(text, /nothing was charged/);
  assert.ok(text.includes(STUDIO.repository));
  assert.match(await storeUnavailable(BUNDLE).text(), new RegExp(nameOf(BUNDLE)));
});
