import assert from "node:assert/strict";
import { execFileSync } from "node:child_process";
import { readFileSync } from "node:fs";
import { test } from "node:test";

import { STUDIO } from "../lib/catalog.ts";
import type { FetchLike } from "../lib/checkout.ts";
import { OPT_IN_FIELD } from "../lib/email-list.ts";
import type { StoreStatusReport } from "../lib/store-status.ts";
import { OFFERED, storeStatus } from "../lib/store-status.ts";
import { BUNDLE, PAID_SLUGS, storeKey } from "../lib/store.ts";

interface PolarFixtureProduct {
  id: string;
  benefits: { id: string }[];
  fields: string[];
}

interface PolarFixtureAnswer {
  items: PolarFixtureProduct[];
}

const isRecord = (value: unknown): value is Record<string, unknown> =>
  typeof value === "object" && value !== null;

const noop = (): void => {
  // Intentional silence for console mocks.
};

// Polar's answer to the site's product read, and what /api/store makes of it, which
// factory/release/test_store_watch.py judges.
const fixtures = new URL(
  "../../factory/release/fixtures/store/",
  import.meta.url
);
const readFixtureJson = (name: string): unknown =>
  JSON.parse(readFileSync(new URL(name, fixtures), "utf-8"));

const parsePolarFixture = (value: unknown): PolarFixtureAnswer => {
  if (!isRecord(value) || !Array.isArray(value.items)) {
    throw new Error("Invalid Polar fixture");
  }
  const items: PolarFixtureProduct[] = [];
  for (const item of value.items) {
    if (
      isRecord(item) &&
      typeof item.id === "string" &&
      Array.isArray(item.benefits)
    ) {
      const benefits: { id: string }[] = [];
      for (const benefit of item.benefits) {
        if (isRecord(benefit) && typeof benefit.id === "string") {
          benefits.push({ id: benefit.id });
        }
      }
      const fields: string[] = [];
      if (Array.isArray(item.attached_custom_fields)) {
        for (const attached of item.attached_custom_fields) {
          if (
            isRecord(attached) &&
            typeof attached.custom_field_id === "string"
          ) {
            fields.push(attached.custom_field_id);
          }
        }
      }
      items.push({ benefits, fields, id: item.id });
    }
  }
  return { items };
};

const rawAnswer = readFixtureJson("polar-products.json");
const answer = parsePolarFixture(rawAnswer);
const [cutline, lineage, edition] = answer.items.map(({ id }) => id);
const KEYS = ["cutline", "lineage", "tract-form", "edition-2027"] as const;
const ENV = {
  POLAR_ACCESS_TOKEN: "polar_oat_test",
  POLAR_PRODUCT_IDS: JSON.stringify({
    cutline,
    "edition-2027": edition,
    lineage,
  }),
  POLAR_SERVER: "production",
} as const;

interface RecordedCall {
  url: URL;
  init: RequestInit | undefined;
}

const polar = (
  response: Response | (() => Promise<Response>)
): { calls: RecordedCall[]; send: FetchLike } => {
  const calls: RecordedCall[] = [];
  const send: FetchLike = async (url, init) => {
    calls.push({ init, url: new URL(url) });
    return typeof response === "function" ? await response() : response.clone();
  };
  return { calls, send };
};

void test("the store status covers every item the site offers", () => {
  assert.deepEqual(OFFERED, [...PAID_SLUGS, BUNDLE].map(storeKey));
  assert.ok(
    OFFERED.length <= 100,
    "one Polar read answers at most 100 products"
  );
});

void test("the store status reports Polar's answer for each configured product", async () => {
  const { send } = polar(Response.json(rawAnswer));
  assert.deepEqual(
    await storeStatus(ENV, send, KEYS),
    readFixtureJson("site.json")
  );
});

void test("the store status names no token, product id, benefit id or custom field id", async () => {
  const { send } = polar(Response.json(rawAnswer));
  const text = JSON.stringify(await storeStatus(ENV, send, KEYS));
  const ids = answer.items.flatMap((product) => [
    product.id,
    ...product.benefits.map(({ id }) => id),
    ...product.fields,
  ]);
  assert.ok(
    answer.items.some(({ fields }) => fields.length > 0),
    "the recorded answer attaches a custom field"
  );
  for (const secret of [ENV.POLAR_ACCESS_TOKEN, ...ids]) {
    assert.ok(!text.includes(secret), secret);
  }
});

void test("the store watch looks for the checkbox the site reads from each order", () => {
  const script =
    "import sys; sys.path.insert(0, sys.argv[1]); import store; print(store.OPT_IN_FIELD)";
  const slug = execFileSync(
    "python3",
    [
      "-I",
      "-c",
      script,
      new URL("../../factory/release", import.meta.url).pathname,
    ],
    { encoding: "utf-8" }
  ).trim();
  assert.equal(
    slug,
    OPT_IN_FIELD,
    "factory/release/store.py OPT_IN_FIELD, the checkout field store_watch.py expects on every product, must equal lib/email-list.ts OPT_IN_FIELD, the one the site reads from each order: change both, and the field's slug in Polar"
  );
});

void test("the site reads every configured product from Polar in one versioned request", async () => {
  const { calls, send } = polar(Response.json(rawAnswer));
  await storeStatus(ENV, send, KEYS);
  assert.equal(calls.length, 1);
  const [firstCall] = calls;
  assert.ok(firstCall !== undefined);
  const { url, init } = firstCall;
  assert.equal(
    `${url.origin}${url.pathname}`,
    "https://api.polar.sh/v1/products/"
  );
  assert.deepEqual(url.searchParams.getAll("id"), [cutline, lineage, edition]);
  assert.equal(url.searchParams.get("limit"), "100");
  const headers = new Headers(init?.headers);
  assert.equal(headers.get("Authorization"), "Bearer polar_oat_test");
  assert.equal(headers.get("Polar-Version"), STUDIO.store.polarVersion);
});

void test("a refused token or a silent Polar leaves every product unread", async (t) => {
  const refused = await storeStatus(
    ENV,
    polar(new Response("expired", { status: 401 })).send,
    KEYS
  );
  assert.equal(refused.polar, 401);
  assert.equal(refused.token, true);
  for (const key of KEYS) {
    assert.equal(refused.items[key]?.product, null, key);
  }
  assert.equal(refused.items.cutline?.configured, true);
  const logged = t.mock.method(console, "error", noop);
  const silent = await storeStatus(
    ENV,
    polar(async () => await Promise.reject(new Error("timeout"))).send,
    KEYS
  );
  assert.equal(silent.polar, 0);
  assert.equal(logged.mock.callCount(), 1);
});

void test("without a token or a product id the site asks Polar nothing", async () => {
  await Promise.all(
    [
      { ...ENV, POLAR_ACCESS_TOKEN: "" },
      { ...ENV, POLAR_PRODUCT_IDS: "{}" },
    ].map(async (env) => {
      const { calls, send } = polar(Response.json(rawAnswer));
      const status = await storeStatus(env, send, KEYS);
      assert.equal(calls.length, 0);
      assert.equal(status.polar, null);
      assert.equal(status.token, env.POLAR_ACCESS_TOKEN.length > 0);
    })
  );
  const sandbox = await storeStatus(
    {},
    polar(Response.json(rawAnswer)).send,
    KEYS
  );
  assert.equal(sandbox.server, "sandbox");
  assert.deepEqual(sandbox.items["tract-form"], {
    configured: false,
    product: null,
  });
});

const parseStoreStatus = (value: unknown): StoreStatusReport => {
  if (!isRecord(value) || !isRecord(value.items)) {
    throw new Error("Expected store status payload");
  }
  return {
    items: Object.fromEntries(
      Object.entries(value.items).map(([key, item]) => [
        key,
        isRecord(item) && typeof item.configured === "boolean"
          ? {
              configured: item.configured,
              product:
                isRecord(item.product) &&
                typeof item.product.is_archived === "boolean" &&
                typeof item.product.is_recurring === "boolean" &&
                Array.isArray(item.product.prices) &&
                Array.isArray(item.product.benefits) &&
                Array.isArray(item.product.checkout_fields)
                  ? {
                      benefits: item.product.benefits.filter(
                        (entry): entry is string => typeof entry === "string"
                      ),
                      checkout_fields: item.product.checkout_fields.filter(
                        (
                          entry
                        ): entry is {
                          slug: string;
                          type: string;
                          required: boolean;
                        } =>
                          isRecord(entry) &&
                          typeof entry.slug === "string" &&
                          typeof entry.type === "string" &&
                          typeof entry.required === "boolean"
                      ),
                      is_archived: item.product.is_archived,
                      is_recurring: item.product.is_recurring,
                      prices: item.product.prices.filter(
                        (
                          entry
                        ): entry is {
                          amount_type: string;
                          price_amount: number;
                          price_currency: string;
                          is_archived: boolean;
                        } =>
                          isRecord(entry) &&
                          typeof entry.amount_type === "string" &&
                          typeof entry.price_amount === "number" &&
                          typeof entry.price_currency === "string" &&
                          typeof entry.is_archived === "boolean"
                      ),
                    }
                  : null,
            }
          : { configured: false, product: null },
      ])
    ),
    polar: typeof value.polar === "number" ? value.polar : null,
    server: value.server === "production" ? "production" : "sandbox",
    token: value.token === true,
  };
};

void test("GET /api/store answers fresh JSON", async (t) => {
  const saved = Object.fromEntries(
    Object.keys(ENV).map((key) => [key, process.env[key]])
  );
  t.after(() => {
    for (const [key, value] of Object.entries(saved)) {
      if (value === undefined) {
        Reflect.deleteProperty(process.env, key);
      } else {
        process.env[key] = value;
      }
    }
  });
  Object.assign(process.env, ENV);
  t.mock.method(
    globalThis,
    "fetch",
    async () => await Promise.resolve(Response.json(rawAnswer))
  );
  const { GET, dynamic } = await import("../app/api/store/route.ts");
  assert.equal(dynamic, "force-dynamic");
  const response = await GET();
  assert.equal(response.status, 200);
  assert.equal(response.headers.get("Cache-Control"), "no-store");
  const status = parseStoreStatus(await response.json());
  assert.deepEqual(Object.keys(status.items), OFFERED);
  const expectedSite = readFixtureJson("site.json");
  assert.ok(isRecord(expectedSite) && isRecord(expectedSite.items));
  assert.deepEqual(status.items.cutline, expectedSite.items.cutline);
});
