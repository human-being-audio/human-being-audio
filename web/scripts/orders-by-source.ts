import { readFileSync } from "node:fs";
import { parseArgs } from "node:util";

import { Config, Effect, Layer, Schema, Stream } from "effect";
import { FetchHttpClient } from "effect/http";

import { bySource, formatReport, soldOrders } from "../lib/order-sources.ts";
import type { PolarOrder } from "../server/polar.ts";
import { Order, OrderPage, Polar, PolarLive } from "../server/polar.ts";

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

// A saved answer: a page ({ items: [...] }), a list of pages, or a list of orders.
const SavedAnswer = Schema.fromJsonString(
  Schema.Union([OrderPage, Schema.Array(OrderPage), Schema.Array(Order)])
);

const saved = (file: string): readonly PolarOrder[] => {
  const answer = Schema.decodeSync(SavedAnswer)(readFileSync(file, "utf-8"));
  if ("items" in answer) {
    return answer.items;
  }
  return answer.flatMap((entry) => ("items" in entry ? entry.items : [entry]));
};

const fromPolar = (since: string | undefined) =>
  Effect.gen(function* readOrders() {
    yield* Config.Redacted("POLAR_ACCESS_TOKEN").pipe(
      Effect.catch(() => Effect.die(`POLAR_ACCESS_TOKEN is not set. ${USAGE}`))
    );
    const polar = yield* Polar;
    return yield* Stream.runCollect(
      polar.orders({
        createdAfter: since === undefined ? undefined : `${since}T00:00:00Z`,
      })
    );
  }).pipe(Effect.provide(PolarLive.pipe(Layer.provide(FetchHttpClient.layer))));

if (values.since !== undefined && !DATE.test(values.since)) {
  throw new Error(USAGE);
}
const orders =
  values.file === undefined
    ? await Effect.runPromise(fromPolar(values.since))
    : saved(values.file);
console.log(formatReport(bySource(soldOrders(orders))));
