import { readFileSync } from "node:fs";
import { parseArgs } from "node:util";

import { polarHeaders } from "../lib/checkout.ts";
import { bySource, formatReport, soldOrders } from "../lib/order-sources.ts";
import { polarApi } from "../lib/store.ts";

// node --env-file=.env.production.local scripts/orders-by-source.ts [--since YYYY-MM-DD]
// node scripts/orders-by-source.ts --file orders.json
// Prints Polar's orders and revenue by utm_source, utm_medium and utm_campaign. It reads every
// order with POLAR_ACCESS_TOKEN (orders:read) from Polar's API, POLAR_SERVER choosing production
// or the sandbox as the site does, or a saved answer of GET /v1/orders/. It changes nothing.
const USAGE =
  "usage: node scripts/orders-by-source.ts [--since YYYY-MM-DD] | --file orders.json";
const DATE = /^\d{4}-\d{2}-\d{2}$/u;

const { values } = parseArgs({
  options: { file: { type: "string" }, since: { type: "string" } },
});

const fetchAll = async (since: string | undefined): Promise<unknown[]> => {
  const token = process.env.POLAR_ACCESS_TOKEN ?? "";
  if (token.length === 0) {
    throw new Error(`POLAR_ACCESS_TOKEN is not set. ${USAGE}`);
  }
  const pages: unknown[] = [];
  for (let page = 1; ; page += 1) {
    const query = new URLSearchParams({
      limit: "100",
      page: String(page),
      ...(since === undefined ? {} : { created_after: `${since}T00:00:00Z` }),
    });
    // Each page waits on the one before: Polar numbers the pages, and stops at max_page.
    // oxlint-disable-next-line no-await-in-loop
    const response = await fetch(`${polarApi()}/orders/?${query}`, {
      headers: polarHeaders(process.env),
      signal: AbortSignal.timeout(15_000),
    });
    if (!response.ok) {
      throw new Error(`Polar orders returned ${response.status}`);
    }
    // oxlint-disable-next-line no-await-in-loop
    const body: unknown = await response.json();
    pages.push(body);
    const maxPage =
      typeof body === "object" &&
      body !== null &&
      "pagination" in body &&
      typeof body.pagination === "object" &&
      body.pagination !== null &&
      "max_page" in body.pagination
        ? Number(body.pagination.max_page)
        : 0;
    if (!(page < maxPage)) {
      return pages;
    }
  }
};

if (values.since !== undefined && !DATE.test(values.since)) {
  throw new Error(USAGE);
}
const payload: unknown =
  values.file === undefined
    ? await fetchAll(values.since)
    : JSON.parse(readFileSync(values.file, "utf-8"));
console.log(formatReport(bySource(soldOrders(payload))));
