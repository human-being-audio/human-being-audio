import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { test } from "node:test";
import { STUDIO } from "../lib/catalog.mjs";
import { BUNDLE, PAID_SLUGS, storeKey } from "../lib/store.mjs";
import { OFFERED, storeStatus } from "../lib/storeStatus.mjs";

// Polar's answer to the site's product read, and what /api/store makes of it, which
// factory/release/test_store_watch.py judges.
const fixtures = new URL("../../factory/release/fixtures/store/", import.meta.url);
const recorded = (name) => JSON.parse(readFileSync(new URL(name, fixtures), "utf8"));
const answer = recorded("polar-products.json");
const [cutline, lineage, edition] = answer.items.map(({ id }) => id);
const KEYS = ["cutline", "lineage", "tract-form", "edition-2027"];
const ENV = {
  POLAR_ACCESS_TOKEN: "polar_oat_test",
  POLAR_SERVER: "production",
  POLAR_PRODUCT_IDS: JSON.stringify({ cutline, lineage, "edition-2027": edition }),
};

function polar(response) {
  const calls = [];
  const send = async (url, init) => {
    calls.push({ url: new URL(url), init });
    return typeof response === "function" ? response() : response.clone();
  };
  return { calls, send };
}

test("the store status covers every item the site offers", () => {
  assert.deepEqual(OFFERED, [...PAID_SLUGS, BUNDLE].map(storeKey));
  assert.ok(OFFERED.length <= 100, "one Polar read answers at most 100 products");
});

test("the store status reports Polar's answer for each configured product", async () => {
  const { send } = polar(Response.json(answer));
  assert.deepEqual(await storeStatus(ENV, send, KEYS), recorded("site.json"));
});

test("the store status names no token, product id or benefit id", async () => {
  const { send } = polar(Response.json(answer));
  const text = JSON.stringify(await storeStatus(ENV, send, KEYS));
  const ids = answer.items.flatMap((product) => [product.id, ...product.benefits.map(({ id }) => id)]);
  for (const secret of [ENV.POLAR_ACCESS_TOKEN, ...ids]) assert.ok(!text.includes(secret), secret);
});

test("the site reads every configured product from Polar in one versioned request", async () => {
  const { calls, send } = polar(Response.json(answer));
  await storeStatus(ENV, send, KEYS);
  assert.equal(calls.length, 1);
  const [{ url, init }] = calls;
  assert.equal(url.origin + url.pathname, "https://api.polar.sh/v1/products/");
  assert.deepEqual(url.searchParams.getAll("id"), [cutline, lineage, edition]);
  assert.equal(url.searchParams.get("limit"), "100");
  assert.equal(init.headers.Authorization, "Bearer polar_oat_test");
  assert.equal(init.headers["Polar-Version"], STUDIO.store.polarVersion);
});

test("a refused token or a silent Polar leaves every product unread", async (t) => {
  const refused = await storeStatus(ENV, polar(new Response("expired", { status: 401 })).send, KEYS);
  assert.equal(refused.polar, 401);
  assert.equal(refused.token, true);
  for (const key of KEYS) assert.equal(refused.items[key].product, null, key);
  assert.equal(refused.items.cutline.configured, true);
  const logged = t.mock.method(console, "error", () => {});
  const silent = await storeStatus(ENV, polar(() => Promise.reject(new Error("timeout"))).send, KEYS);
  assert.equal(silent.polar, 0);
  assert.equal(logged.mock.callCount(), 1);
});

test("without a token or a product id the site asks Polar nothing", async () => {
  for (const env of [{ ...ENV, POLAR_ACCESS_TOKEN: "" }, { ...ENV, POLAR_PRODUCT_IDS: "{}" }]) {
    const { calls, send } = polar(Response.json(answer));
    const status = await storeStatus(env, send, KEYS);
    assert.equal(calls.length, 0);
    assert.equal(status.polar, null);
    assert.equal(status.token, Boolean(env.POLAR_ACCESS_TOKEN));
  }
  const sandbox = await storeStatus({}, polar(Response.json(answer)).send, KEYS);
  assert.equal(sandbox.server, "sandbox");
  assert.deepEqual(sandbox.items["tract-form"], { configured: false, product: null });
});

test("GET /api/store answers fresh JSON", async (t) => {
  const saved = Object.fromEntries(Object.keys(ENV).map((key) => [key, process.env[key]]));
  t.after(() => {
    for (const [key, value] of Object.entries(saved)) {
      if (value === undefined) delete process.env[key];
      else process.env[key] = value;
    }
  });
  Object.assign(process.env, ENV);
  t.mock.method(globalThis, "fetch", async () => Response.json(answer));
  const { GET, dynamic } = await import("../app/api/store/route.js");
  assert.equal(dynamic, "force-dynamic");
  const response = await GET();
  assert.equal(response.status, 200);
  assert.equal(response.headers.get("Cache-Control"), "no-store");
  const status = await response.json();
  assert.deepEqual(Object.keys(status.items), OFFERED);
  assert.deepEqual(status.items.cutline, recorded("site.json").items.cutline);
});
