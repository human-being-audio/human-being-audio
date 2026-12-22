import assert from "node:assert/strict";
import { execFileSync } from "node:child_process";
import { readFileSync } from "node:fs";
import { test } from "node:test";

import { Effect, Layer, ManagedRuntime } from "effect";
import { FetchHttpClient } from "effect/http";

import { STUDIO } from "../lib/catalog.ts";
import { OPT_IN_FIELD } from "../lib/email-list.ts";
import type { StoreStatusReport } from "../lib/store-status.ts";
import { OFFERED } from "../lib/store-status.ts";
import { BUNDLE, isOffered, PAID_SLUGS, storeKey } from "../lib/store.ts";
import { PolarLive } from "../server/polar.ts";
import {
  STORE_STATUS_CACHE_CONTROL,
  storeStatus,
  storeStatusResponse,
} from "../server/store-status.ts";
import { capturedLogs, environment, fakeFetch, runWith } from "./effect.ts";
import { PAID_ONLY } from "./listing.ts";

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
const [cutline, subprint, edition] = answer.items.map(({ id }) => id);
const KEYS = ["cutline", "subprint", "tract-form", "edition-2027"] as const;
const ENV = {
  POLAR_ACCESS_TOKEN: "polar_oat_test",
  POLAR_PRODUCT_IDS: JSON.stringify({
    cutline,
    "edition-2027": edition,
    subprint,
  }),
  POLAR_SERVER: "production",
} as const;

const services = (
  respond: Parameters<typeof fakeFetch>[0],
  variables: Record<string, string>
) => {
  const fetch = fakeFetch(respond);
  const logs = capturedLogs();
  const layer = PolarLive.pipe(
    Layer.provideMerge(
      Layer.mergeAll(
        FetchHttpClient.layer,
        fetch.layer,
        environment(variables),
        logs.layer
      )
    )
  );
  return { calls: fetch.calls, layer, logs: logs.logs };
};

// The store status of a deployment with these variables, from a Polar that answers `respond`.
const statusOf = async (
  respond: Parameters<typeof fakeFetch>[0],
  variables: Record<string, string> = ENV
) => {
  const { calls, layer, logs } = services(respond, variables);
  const report = await runWith(layer, storeStatus(KEYS));
  return { calls, logs, report };
};

const products = (): Response => Response.json(rawAnswer);

void test("the store status covers every item the site offers", () => {
  assert.deepEqual(
    OFFERED,
    [...PAID_SLUGS, ...(isOffered(BUNDLE) ? [BUNDLE] : [])].map(storeKey)
  );
  assert.equal(isOffered(BUNDLE), PAID_SLUGS.length > 0);
  assert.ok(
    OFFERED.length <= 100,
    "one Polar read answers at most 100 products"
  );
});

void test("the store status reports Polar's answer for each configured product", async () => {
  const { logs, report } = await statusOf(products);
  assert.deepEqual(report, readFixtureJson("site.json"));
  assert.deepEqual(logs, []);
});

void test("the store status names no token, product id, benefit id or custom field id", async () => {
  const { report } = await statusOf(products);
  const text = JSON.stringify(report);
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
  const { calls } = await statusOf(products);
  assert.equal(calls.length, 1);
  const [firstCall] = calls;
  assert.ok(firstCall !== undefined);
  const url = new URL(firstCall.request.url);
  assert.equal(
    `${url.origin}${url.pathname}`,
    "https://api.polar.sh/v1/products/"
  );
  assert.deepEqual(url.searchParams.getAll("id"), [cutline, subprint, edition]);
  assert.equal(url.searchParams.get("limit"), "100");
  const { headers } = firstCall.request;
  assert.equal(headers.get("Authorization"), "Bearer polar_oat_test");
  assert.equal(headers.get("Polar-Version"), STUDIO.store.polarVersion);
});

void test("a refused token or a silent Polar leaves every product unread", async () => {
  const refused = await statusOf(
    () => new Response("expired", { status: 401 })
  );
  assert.equal(refused.report.polar, 401);
  assert.equal(refused.report.token, true);
  for (const key of KEYS) {
    assert.equal(refused.report.items[key]?.product, null, key);
  }
  assert.equal(refused.report.items.cutline?.configured, true);
  assert.deepEqual(refused.logs, [], "the watch says what a refusal means");
  for (const respond of [
    async () => await Promise.reject(new Error("timeout")),
    () => new Response("<html>"),
  ]) {
    // oxlint-disable-next-line no-await-in-loop -- one Polar at a time
    const silent = await statusOf(respond);
    assert.equal(silent.report.polar, 0);
    assert.equal(silent.calls.length, 1, "the store watch asks again itself");
    assert.equal(silent.logs.length, 1);
    assert.equal(silent.logs[0]?.level, "Error");
  }
});

void test("without a token or a product id the site asks Polar nothing", async () => {
  for (const variables of [
    { ...ENV, POLAR_ACCESS_TOKEN: "" },
    { ...ENV, POLAR_PRODUCT_IDS: "{}" },
  ]) {
    // oxlint-disable-next-line no-await-in-loop -- one deployment at a time
    const { calls, report } = await statusOf(products, variables);
    assert.equal(calls.length, 0);
    assert.equal(report.polar, null);
    assert.equal(report.token, variables.POLAR_ACCESS_TOKEN.length > 0);
  }
  const sandbox = await statusOf(products, {});
  assert.equal(sandbox.report.server, "sandbox");
  assert.deepEqual(sandbox.report.items["tract-form"], {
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
                typeof item.product.name === "string" &&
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
                      name: item.product.name,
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

void test(
  "GET /api/store caches Polar's answer for 60s and never edge-caches transient blips",
  PAID_ONLY,
  async (t) => {
    const { dynamic } = await import("../app/api/store/route.ts");
    assert.equal(dynamic, "force-dynamic");
    const env = services(products, ENV);
    const runtime = ManagedRuntime.make(env.layer);
    t.after(async () => {
      await runtime.dispose();
    });
    const [first, second] = await runtime.runPromise(
      Effect.all([storeStatusResponse(), storeStatusResponse()], {
        concurrency: "unbounded",
      })
    );
    assert.equal(
      env.calls.length,
      1,
      "concurrent /api/store reads share one Polar request within the 60s TTL"
    );
    assert.equal(first.status, 200);
    assert.equal(
      first.headers.get("Cache-Control"),
      STORE_STATUS_CACHE_CONTROL
    );
    assert.equal(
      second.headers.get("Cache-Control"),
      STORE_STATUS_CACHE_CONTROL
    );
    const status = parseStoreStatus(await first.json());
    assert.deepEqual(Object.keys(status.items), OFFERED);
    const expectedSite = readFixtureJson("site.json");
    assert.ok(isRecord(expectedSite) && isRecord(expectedSite.items));
    assert.deepEqual(status.items.cutline, expectedSite.items.cutline);

    const third = await runtime.runPromise(storeStatusResponse());
    assert.equal(third.status, 200);
    assert.equal(
      env.calls.length,
      1,
      "subsequent reads within 60s reuse PolarLive's cached product response"
    );

    const blip = await runWith(
      services(() => new Response("bad gateway", { status: 502 }), ENV).layer,
      storeStatusResponse()
    );
    assert.equal(blip.status, 200);
    assert.equal(blip.headers.get("Cache-Control"), "no-store");
  }
);
