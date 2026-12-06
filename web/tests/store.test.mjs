import assert from "node:assert/strict";
import { readFileSync, readdirSync } from "node:fs";
import { sep } from "node:path";
import { test } from "node:test";
import robots from "../app/robots.js";
import { PRODUCT_SLUGS, PRODUCTS_BY_SLUG, STUDIO } from "../lib/catalog.mjs";
import { BUYER_COOKIE, buyerIp, completedOrder, createCheckout, returnPath, storeUnavailable } from "../lib/checkout.mjs";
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
  assert.equal(seen.body.return_url, "https://example.test/#buy");
  // No address known: Polar isn't sent one, rather than a wrong one.
  assert.ok(!("customer_ip_address" in seen.body));
});

test("a checkout passes Polar the buyer's address and the page to go back to", async () => {
  const slug = PAID_SLUGS[0];
  let body;
  await createCheckout(
    { productId: "prod-1", item: slug, origin: "https://example.test", ip: "203.0.113.7" },
    { POLAR_ACCESS_TOKEN: "t" },
    async (_url, init) => {
      body = JSON.parse(init.body);
      return Response.json({ id: "c1", url: "https://sandbox.polar.sh/checkout/c1" }, { status: 201 });
    },
  );
  assert.equal(body.customer_ip_address, "203.0.113.7");
  assert.equal(body.return_url, "https://example.test/plugins/" + slug);
  assert.equal(returnPath(BUNDLE), "/#buy");
  assert.equal(returnPath(storeKey(BUNDLE)), "/#buy");
  assert.ok(readdirSync("app/plugins").includes("[slug]"), "plug-in pages live at /plugins/<slug>");
  for (const slug of PAID_SLUGS) assert.equal(returnPath(slug), "/plugins/" + slug);
});

test("the buyer's address is the first one Vercel forwards, and only ever an address", () => {
  const ip = (headers) => buyerIp(new Headers(headers));
  assert.equal(ip({ "x-forwarded-for": "203.0.113.7, 10.0.0.1" }), "203.0.113.7");
  assert.equal(ip({ "x-forwarded-for": " 2001:db8::1 " }), "2001:db8::1");
  assert.equal(ip({ "x-real-ip": "198.51.100.2" }), "198.51.100.2");
  assert.equal(ip({ "x-forwarded-for": "unknown" }), null);
  assert.equal(ip({ "x-forwarded-for": "<script>" }), null);
  assert.equal(ip({}), null);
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
  const response = await GET(
    new Request(preview + checkoutHref(slug), { headers: { "x-forwarded-for": "203.0.113.7, 76.76.21.21" } }),
  );
  assert.equal(response.status, 303);
  assert.equal(response.headers.get("Location"), "https://sandbox.polar.sh/checkout/c1");
  assert.equal(body.success_url, preview + "/thanks?checkout_id={CHECKOUT_ID}");
  assert.equal(body.return_url, preview + "/plugins/" + slug);
  assert.equal(body.customer_ip_address, "203.0.113.7");
  const cookie = response.headers.get("Set-Cookie");
  const nonce = new RegExp("^" + BUYER_COOKIE + "=([0-9a-f-]{36});").exec(cookie)?.[1];
  assert.ok(nonce, cookie);
  assert.equal(body.metadata.buyer, nonce);
  for (const part of ["Path=/thanks", "HttpOnly", "SameSite=Lax", "Secure"]) assert.ok(cookie.includes("; " + part), part);
  assert.notEqual(new URL(body.success_url).origin, new URL(STUDIO.website).origin);
});

const CHECKOUT = "0b1e2c3d-4e5f-4a6b-8c7d-9e0f1a2b3c4d";
const NONCE = "7c9e6679-7425-40de-944b-e07fc1f90ae7";
const NOW = Date.parse("2026-12-05T12:00:00Z");

// The checkout made its customer: the customer's only order is this checkout's, and newer.
const firstOrder = {
  items: [{ checkout_id: CHECKOUT, customer: { created_at: "2026-12-05T11:05:00Z" } }],
  pagination: { total_count: 1, max_page: 1 },
};
const PORTAL_LINK = "https://polar.sh/human-being-audio/portal?customer_session_token=polar_mst_x";

// A Polar that answers the thanks page's calls: the checkout, the customer's orders, then a
// customer session.
function polarFor(checkout, { orders = { status: 200, body: firstOrder }, session = { status: 201, body: { customer_portal_url: PORTAL_LINK } } } = {}) {
  const calls = [];
  const send = async (url, init) => {
    calls.push({ url, method: init.method, body: init.body && JSON.parse(init.body), auth: init.headers.Authorization });
    if (url.endsWith("/customer-sessions/")) return Response.json(session.body, { status: session.status });
    if (url.includes("/orders/")) return Response.json(orders.body, { status: orders.status });
    return checkout ? Response.json(checkout) : new Response("Not found", { status: 404 });
  };
  return { calls, send };
}

const paid = {
  id: CHECKOUT,
  status: "succeeded",
  customer_id: "cust-1",
  created_at: "2026-12-05T11:00:00Z",
  expires_at: "2026-12-06T10:00:00Z",
  metadata: { item: PAID_SLUGS[0], buyer: NONCE },
  product: { name: "Polar's own name" },
};

test("after paying, the thanks page names the purchase and opens the downloads signed in", async (t) => {
  t.mock.method(console, "error", () => {});
  const env = { POLAR_ACCESS_TOKEN: "polar_oat_test" };
  const { calls, send } = polarFor(paid);
  const order = await completedOrder(CHECKOUT, NONCE, env, send, NOW);
  assert.deepEqual(order, { product: nameOf(PAID_SLUGS[0]), portal: PORTAL_LINK });
  assert.deepEqual(
    calls.map(({ url, method }) => [method, url]),
    [
      ["GET", "https://sandbox-api.polar.sh/v1/checkouts/" + CHECKOUT],
      ["GET", "https://sandbox-api.polar.sh/v1/orders/?customer_id=cust-1&limit=2"],
      ["POST", "https://sandbox-api.polar.sh/v1/customer-sessions/"],
    ],
  );
  assert.deepEqual(calls[2].body, { customer_id: "cust-1" });
  assert.ok(calls.every(({ auth }) => auth === "Bearer polar_oat_test"));

  const bundle = await completedOrder(CHECKOUT, NONCE, env, polarFor({ ...paid, metadata: { item: "edition-2027", buyer: NONCE } }).send, NOW);
  assert.equal(bundle.product, `${STUDIO.store.bundle.name} 2027`);
  const unknown = await completedOrder(CHECKOUT, NONCE, env, polarFor({ ...paid, metadata: { buyer: NONCE } }).send, NOW);
  assert.equal(unknown.product, "Polar's own name");
});

test("the thanks page opens downloads only for a paid checkout still inside its lifetime", async (t) => {
  t.mock.method(console, "error", () => {});
  const env = { POLAR_ACCESS_TOKEN: "t" };
  const none = { product: null, portal: null };
  for (const status of ["open", "confirmed", "expired", "failed"]) {
    assert.deepEqual(await completedOrder(CHECKOUT, NONCE, env, polarFor({ ...paid, status }).send, NOW), none, status);
  }
  const late = polarFor({ ...paid, expires_at: "2026-12-05T11:59:59Z" });
  assert.deepEqual(await completedOrder(CHECKOUT, NONCE, env, late.send, NOW), { product: nameOf(PAID_SLUGS[0]), portal: null });
  assert.equal(late.calls.length, 1, "no customer session once the checkout has expired");
  // An id that isn't a checkout's, or a deployment without a store, never reaches Polar.
  for (const [id, envHere] of [["c1", env], [undefined, env], [["a", "b"], env], [CHECKOUT, {}]]) {
    const polar = polarFor(paid);
    assert.deepEqual(await completedOrder(id, NONCE, envHere, polar.send, NOW), none);
    assert.equal(polar.calls.length, 0);
  }
});

test("only the browser that started the checkout gets its downloads opened", async () => {
  const env = { POLAR_ACCESS_TOKEN: "t" };
  const none = { product: null, portal: null };
  // No cookie, or a malformed one: Polar is never asked.
  for (const nonce of [undefined, "", "x; Path=/"]) {
    const polar = polarFor(paid);
    assert.deepEqual(await completedOrder(CHECKOUT, nonce, env, polar.send, NOW), none);
    assert.equal(polar.calls.length, 0);
  }
  // Someone else's checkout id, with their own cookie: no name, no session.
  const other = polarFor(paid);
  assert.deepEqual(await completedOrder(CHECKOUT, "11111111-2222-4333-8444-555555555555", env, other.send, NOW), none);
  assert.equal(other.calls.length, 1);
  // A checkout made without a nonce opens nothing either.
  const bare = polarFor({ ...paid, metadata: { item: PAID_SLUGS[0] } });
  assert.deepEqual(await completedOrder(CHECKOUT, NONCE, env, bare.send, NOW), none);
});

test("paying with someone else's email never opens their portal", async (t) => {
  t.mock.method(console, "error", () => {});
  const env = { POLAR_ACCESS_TOKEN: "t" };
  const named = { product: nameOf(PAID_SLUGS[0]), portal: null };
  const order = (customer_created_at, checkout_id = CHECKOUT) => ({ checkout_id, customer: { created_at: customer_created_at } });
  const cases = {
    // Polar filed the checkout under a customer who existed before it.
    "an existing customer": { items: [order("2026-01-01T00:00:00Z")], pagination: { total_count: 1 } },
    // The customer has bought before: their other orders aren't this buyer's to open.
    "a customer with other orders": {
      items: [order("2026-12-05T11:05:00Z"), order("2026-12-05T11:05:00Z", "other")],
      pagination: { total_count: 2 },
    },
    "a customer whose order is another checkout's": { items: [order("2026-12-05T11:05:00Z", "other")], pagination: { total_count: 1 } },
    "an order Polar hasn't listed yet": { items: [], pagination: { total_count: 0 } },
  };
  for (const [name, body] of Object.entries(cases)) {
    const polar = polarFor(paid, { orders: { status: 200, body } });
    assert.deepEqual(await completedOrder(CHECKOUT, NONCE, env, polar.send, NOW), named, name);
    assert.ok(!polar.calls.some(({ url }) => url.endsWith("/customer-sessions/")), name + " gets no session");
  }
  // A token without orders:read can't tell, so it signs nobody in.
  const scope = polarFor(paid, { orders: { status: 403, body: { detail: "insufficient_scope" } } });
  assert.deepEqual(await completedOrder(CHECKOUT, NONCE, env, scope.send, NOW), named);
  assert.ok(!scope.calls.some(({ url }) => url.endsWith("/customer-sessions/")));
});

test("when Polar can't help, the thanks page falls back to the portal's sign-in", async (t) => {
  const errors = t.mock.method(console, "error", () => {});
  const env = { POLAR_ACCESS_TOKEN: "t" };
  assert.deepEqual(await completedOrder(CHECKOUT, NONCE, env, polarFor(null).send, NOW), { product: null, portal: null });
  // A token without customer_sessions:write still names the purchase.
  const scope = polarFor(paid, { session: { status: 403, body: { detail: "insufficient_scope" } } });
  assert.deepEqual(await completedOrder(CHECKOUT, NONCE, env, scope.send, NOW), { product: nameOf(PAID_SLUGS[0]), portal: null });
  const insecure = polarFor(paid, { session: { status: 201, body: { customer_portal_url: "http://polar.sh/x" } } });
  assert.equal((await completedOrder(CHECKOUT, NONCE, env, insecure.send, NOW)).portal, null);
  const down = async () => {
    throw new Error("timed out");
  };
  assert.deepEqual(await completedOrder(CHECKOUT, NONCE, env, down, NOW), { product: null, portal: null });
  // The signed-in link is never logged.
  assert.ok(errors.mock.calls.every(({ arguments: args }) => !String(args[0]).includes("customer_session_token")));
});

test("the thanks page keeps the portal's sign-in as its fallback and counts the checkout", () => {
  const page = readFileSync("app/thanks/page.jsx", "utf8");
  assert.match(page, /href=\{order\.portal \?\? PORTAL\}/);
  assert.match(page, /<TrackOnce name="checkout_completed" param="checkout_id" \/>/);
  assert.match(page, /referrer: "no-referrer"/);
  assert.match(page, /completedOrder\(checkoutId, \(await cookies\(\)\)\.get\(BUYER_COOKIE\)\?\.value\)/);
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
