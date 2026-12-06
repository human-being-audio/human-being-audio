import assert from "node:assert/strict";
import { readFileSync, readdirSync } from "node:fs";
import { sep } from "node:path";
import { test } from "node:test";
import robots from "../app/robots.js";
import { PRODUCT_SLUGS, PRODUCTS_BY_SLUG, STUDIO } from "../lib/catalog.mjs";
import { createCheckout, storeUnavailable } from "../lib/checkout.mjs";
import {
  BUNDLE,
  EDITION,
  EDITION_SLUGS,
  PAID_SLUGS,
  PORTAL,
  SUPPORT_EMAIL,
  checkoutHref,
  isStoreDownload,
  nameOf,
  parseSelection,
  polarApi,
  polarProductIds,
  productOffer,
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

test("buyers find their downloads in Polar's portal and write to the studio's own address", () => {
  assert.match(PORTAL, /^https:\/\/polar\.sh\/[a-z0-9-]+\/portal$/, "PORTAL is the live store's customer portal on polar.sh");
  assert.ok(
    SUPPORT_EMAIL.endsWith("@" + new URL(STUDIO.website).hostname),
    "SUPPORT_EMAIL is an address at the website's own domain, which the studio controls",
  );
});

test("the bundle sells as the edition on sale, keyed by its year", () => {
  assert.equal(storeKey(BUNDLE), "edition-" + EDITION);
  assert.equal(nameOf(BUNDLE), STUDIO.store.bundle.name + " " + EDITION);
  for (const slug of PAID_SLUGS) assert.equal(storeKey(slug), slug);
});

test("every installer of a paid product, and only of a paid product, comes from the store", () => {
  for (const slug of PRODUCT_SLUGS) {
    const paid = STUDIO.products[slug].tier === "paid";
    for (const os of ["macos", "windows", "linux"]) assert.equal(isStoreDownload(slug, os), paid, slug + " " + os);
  }
});

test("a Buy link names one paid product or the bundle, and nothing else is sold", () => {
  const read = (href) => parseSelection(new URL(href, STUDIO.website).searchParams);
  for (const key of [...PAID_SLUGS, BUNDLE]) assert.equal(read(checkoutHref(key)), key);
  assert.equal(read("/api/checkout?item=" + free[0]), null);
  assert.equal(read("/api/checkout?item=nope"), null);
  assert.equal(read("/api/checkout"), null);
});

test("store configuration defaults to the sandbox and logs a bad product map", (t) => {
  const logged = t.mock.method(console, "error", () => {});
  assert.equal(polarApi({}), "https://sandbox-api.polar.sh/v1");
  assert.equal(polarApi({ POLAR_SERVER: "production" }), "https://api.polar.sh/v1");
  assert.deepEqual(polarProductIds({ POLAR_PRODUCT_IDS: '{"edition-2027":"p1"}' }), { "edition-2027": "p1" });
  assert.equal(logged.mock.callCount(), 0);
  assert.deepEqual(polarProductIds({ POLAR_PRODUCT_IDS: "{not json" }), {});
  assert.equal(logged.mock.callCount(), 1);
  assert.match(logged.mock.calls[0].arguments[0], /POLAR_PRODUCT_IDS/);
});

test("a deployment sells only what its store has a product and a token for", (t) => {
  t.mock.method(console, "error", () => {});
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

test("a sold product's card offers Buy with or without a GitHub release", () => {
  const product = PRODUCTS_BY_SLUG[PAID_SLUGS[0]];
  const env = { POLAR_ACCESS_TOKEN: "t", POLAR_PRODUCT_IDS: JSON.stringify({ [product.slug]: "p1" }) };
  const installer = { os: "macos", url: "https://github.com/a.pkg", store: true };
  const archive = { os: "linux", url: "https://github.com/a.tar.gz", store: true };
  const sold = productOffer(product, env);
  // The offer takes no release: Buy can't depend on GitHub's answer.
  assert.equal(sold.buy, checkoutHref(product.slug));
  assert.equal(sold.linked(installer), false);
  assert.equal(sold.linked(archive), false);
  assert.equal(sold.linked({ os: "windows", store: true }), false);
  const unsold = productOffer(product, {});
  assert.equal(unsold.buy, null);
  assert.equal(unsold.linked(installer), true);
  assert.equal(unsold.linked(archive), true);
  assert.equal(unsold.linked({ os: "windows", store: true }), false);
  const freeProduct = PRODUCTS_BY_SLUG[free[0]];
  const freeEnv = { POLAR_ACCESS_TOKEN: "t", POLAR_PRODUCT_IDS: JSON.stringify({ [free[0]]: "p2" }) };
  assert.equal(productOffer(freeProduct, freeEnv).buy, null);
  assert.equal(productOffer(freeProduct, freeEnv).linked({ os: "linux", url: "https://github.com/b.tar.gz" }), true);
});

test("crawlers stay off Buy links: every one is nofollow and robots.txt disallows /api/", () => {
  const app = new URL("../app/", import.meta.url);
  const buys = readdirSync(app, { recursive: true })
    .filter((file) => file.endsWith(".jsx"))
    .flatMap((file) =>
      [...readFileSync(new URL(file, app), "utf8").matchAll(/<a\b[^>]*>/g)].map(([tag]) => ({ file: file.split(sep).join("/"), tag })),
    )
    .filter(({ tag }) => tag.includes('data-track="buy"'));
  // The bundle on the catalogue, and a plug-in page's offer and buy bar.
  assert.deepEqual([...new Set(buys.map(({ file }) => file))].sort(), ["page.jsx", "plugins/ProductOffer.jsx", "plugins/[slug]/page.jsx"]);
  for (const { file, tag } of buys) assert.match(tag, /rel="nofollow"/, file);
  const rules = [robots().rules].flat();
  assert.ok(rules.some((rule) => rule.userAgent === "*" && [rule.disallow].flat().includes("/api/")));
  assert.ok(checkoutHref(BUNDLE).startsWith("/api/"));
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
  // Polar's API version comes from the catalogue, which factory/release/store.py reads too.
  assert.match(STUDIO.store.polarVersion, /^\d{4}-\d{2}$/);
  assert.equal(seen.init.headers["Polar-Version"], STUDIO.store.polarVersion);
  assert.deepEqual(seen.body.products, ["prod-1"]);
  assert.equal(seen.body.success_url, "https://example.test/thanks?checkout_id={CHECKOUT_ID}");
  assert.deepEqual(seen.body.metadata, { item: BUNDLE });
});

test("a refused or malformed checkout is an error, never a redirect", async () => {
  const args = [{ productId: "p", item: BUNDLE, origin: "https://example.test" }, { POLAR_ACCESS_TOKEN: "t" }];
  await assert.rejects(createCheckout(...args, async () => new Response("no", { status: 422 })), /422: no$/);
  await assert.rejects(createCheckout(...args, async () => Response.json({ url: "http://insecure" })), /no URL/);
});

test("a refused checkout keeps Polar's reason, cut short", async () => {
  const args = [{ productId: "p", item: BUNDLE, origin: "https://example.test" }, { POLAR_ACCESS_TOKEN: "t" }];
  const detail = { detail: [{ loc: ["body", "products", 0], msg: "Product does not exist.", type: "value_error" }] };
  await assert.rejects(
    createCheckout(...args, async () => Response.json(detail, { status: 422 })),
    (error) => error.message.startsWith("Polar checkout returned 422: ") && error.message.includes("Product does not exist."),
  );
  await assert.rejects(
    createCheckout(...args, async () => new Response("x".repeat(5000), { status: 500 })),
    (error) => error.message.length < 600,
  );
});

test("a checkout returns the buyer to the deployment they bought from", async (t) => {
  const slug = PAID_SLUGS[0];
  const env = {
    POLAR_ACCESS_TOKEN: "polar_oat_test",
    POLAR_PRODUCT_IDS: JSON.stringify({ [slug]: "prod-1" }),
    VERCEL_WEB_ANALYTICS_DISABLE_LOGS: "1",
  };
  const saved = Object.fromEntries(Object.keys(env).map((key) => [key, process.env[key]]));
  t.after(() => {
    for (const [key, value] of Object.entries(saved)) {
      if (value === undefined) delete process.env[key];
      else process.env[key] = value;
    }
  });
  Object.assign(process.env, env);
  t.mock.method(console, "log", () => {}); // analytics has no Vercel endpoint here
  let body;
  t.mock.method(globalThis, "fetch", async (_url, init) => {
    body = JSON.parse(init.body);
    return Response.json({ id: "c1", url: "https://sandbox.polar.sh/checkout/c1" }, { status: 201 });
  });
  const { GET } = await import("../app/api/checkout/route.js");
  const preview = "https://studio-git-branch.vercel.app";
  const response = await GET(new Request(preview + checkoutHref(slug)));
  assert.equal(response.status, 303);
  assert.equal(response.headers.get("Location"), "https://sandbox.polar.sh/checkout/c1");
  assert.equal(body.success_url, preview + "/thanks?checkout_id={CHECKOUT_ID}");
  assert.notEqual(new URL(body.success_url).origin, new URL(STUDIO.website).origin);
});

test("when the store can't take an order the buyer gets an answer, not a crash", async () => {
  const response = storeUnavailable(PAID_SLUGS[0]);
  assert.ok(response instanceof Response);
  assert.equal(response.status, 503);
  assert.equal(response.headers.get("Retry-After"), "300");
  const text = await response.text();
  assert.match(text, new RegExp(STUDIO.products[PAID_SLUGS[0]].name));
  assert.match(text, /nothing was charged/);
  assert.ok(text.includes(SUPPORT_EMAIL), "a buyer the store can't serve learns where to write");
  assert.ok(text.includes(STUDIO.repository));
  assert.match(await storeUnavailable(BUNDLE).text(), new RegExp(nameOf(BUNDLE)));
});
