import assert from "node:assert/strict";
import { execFileSync } from "node:child_process";
import { mkdtempSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import path from "node:path";
import { test } from "node:test";

import type { SourcedOrder } from "../lib/order-sources.ts";
import { bySource, formatReport, soldOrders } from "../lib/order-sources.ts";

// Fields as GET /v1/orders/ documents them (https://polar.sh/docs/api-reference/orders/list):
// a page of { items, pagination }, amounts in cents, the checkout's metadata on each order.
const order = (
  id: string,
  fields: Partial<SourcedOrder> & Record<string, unknown>
): SourcedOrder & Record<string, unknown> => ({
  billing_reason: "purchase",
  checkout_id: `${id}-checkout`,
  created_at: "2026-12-12T15:00:00Z",
  currency: "usd",
  customer: { created_at: "2026-12-12T14:59:00Z", id: "cus_1" },
  customer_id: "cus_1",
  discount_amount: 0,
  id,
  items: [{ amount: 4900, id: `${id}-item`, label: "Nitride", tax_amount: 0 }],
  metadata: {},
  modified_at: null,
  net_amount: 4900,
  paid: true,
  product: { id: "prod-1", name: "Nitride" },
  refunded_amount: 0,
  refunded_tax_amount: 0,
  status: "paid",
  subtotal_amount: 4900,
  tax_amount: 0,
  total_amount: 4900,
  ...fields,
});

const youtube = {
  buyer: "7c9e6679-7425-40de-944b-e07fc1f90ae7",
  item: "nitride",
  utm_campaign: "nitride",
  utm_medium: "video",
  utm_source: "youtube",
};

const PAGES = [
  {
    items: [
      order("o1", { metadata: youtube }),
      order("o2", {
        metadata: youtube,
        refunded_amount: 4900,
        status: "refunded",
      }),
      order("o3", {
        currency: "eur",
        metadata: youtube,
        net_amount: 4500,
      }),
      order("o4", { metadata: { item: "bundle" }, net_amount: 19_900 }),
    ],
    pagination: { max_page: 2, total_count: 6 },
  },
  {
    items: [
      order("o5", { metadata: youtube, paid: false, status: "pending" }),
      order("o6", {
        metadata: {
          item: "bundle",
          utm_campaign: "newsletter-2027-01",
          utm_medium: "email",
          utm_source: "newsletter",
        },
        net_amount: 19_900,
        refunded_amount: 9900,
        status: "partially_refunded",
      }),
    ],
    pagination: { max_page: 2, total_count: 6 },
  },
];

const ORDERS = PAGES.flatMap(({ items }) => items);

void test("orders that kept money are grouped by source, medium and campaign, net of refunds", () => {
  const rows = bySource(soldOrders(ORDERS));
  assert.deepEqual(rows, [
    {
      campaign: "nitride",
      medium: "video",
      orders: 2,
      revenue: { EUR: 4500, USD: 4900 },
      source: "youtube",
    },
    {
      campaign: "(none)",
      medium: "(none)",
      orders: 1,
      revenue: { USD: 19_900 },
      source: "(none)",
    },
    {
      campaign: "newsletter-2027-01",
      medium: "email",
      orders: 1,
      revenue: { USD: 10_000 },
      source: "newsletter",
    },
  ]);
  assert.equal(soldOrders(PAGES[0]?.items ?? []).length, 3);
  assert.equal(
    formatReport(rows),
    [
      "source      medium  campaign            orders  revenue",
      "youtube     video   nitride             2       EUR 45.00, USD 49.00",
      "(none)      (none)  (none)              1       USD 199.00",
      "newsletter  email   newsletter-2027-01  1       USD 100.00",
    ].join("\n")
  );
});

const script = new URL("../scripts/orders-by-source.ts", import.meta.url)
  .pathname;

// The script's report of a saved answer, read without a token.
const reportOf = (answer: unknown): string => {
  const file = path.join(mkdtempSync(path.join(tmpdir(), "orders-")), "o.json");
  writeFileSync(file, JSON.stringify(answer));
  const env = { ...process.env };
  Reflect.deleteProperty(env, "POLAR_ACCESS_TOKEN");
  return execFileSync(process.execPath, [script, "--file", file], {
    encoding: "utf-8",
    env,
    stdio: ["ignore", "pipe", "pipe"],
  }).trim();
};

void test("the orders script reads a saved Polar answer without a token", () => {
  const report = formatReport(bySource(soldOrders(ORDERS)));
  assert.equal(reportOf(PAGES), report, "a list of pages");
  assert.equal(reportOf(ORDERS), report, "a list of orders");
  assert.equal(
    reportOf(PAGES[0]),
    formatReport(bySource(soldOrders(PAGES[0]?.items ?? []))),
    "one page"
  );
  // A refusal saved in place of the orders is an error, not an empty report.
  assert.throws(() => reportOf({ detail: "Unauthorized" }));
});
