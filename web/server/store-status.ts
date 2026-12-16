import { Effect } from "effect";

import { configuredIds, OFFERED, storeReport } from "../lib/store-status.ts";
import type { StoreReading } from "../lib/store-status.ts";
import type { PolarUndecodable, PolarUnreachable } from "./polar.ts";
import { Polar } from "./polar.ts";

type Answer = Pick<StoreReading, "polar" | "products">;

const unasked: Answer = { polar: null, products: [] };

// No answer the watch can read: logged here, and 0 for the watch, which asks again.
const silent = (failure: PolarUndecodable | PolarUnreachable) =>
  Effect.logError("The store status could not read Polar", failure).pipe(
    Effect.as<Answer>({ polar: 0, products: [] })
  );

// The store as GET /api/store reports it (lib/store-status.ts): one read of every configured
// product, whatever Polar answers.
export const storeStatus = Effect.fn("storeStatus")(function* (
  keys: readonly string[] = OFFERED
) {
  const polar = yield* Polar;
  const { productIds, server, token } = polar.store;
  const ids = configuredIds(productIds, keys);
  const answer: Answer =
    token && ids.length > 0
      ? yield* polar.products(ids).pipe(
          Effect.map((products): Answer => ({ polar: 200, products })),
          Effect.catchTags({
            PolarRefused: ({ status }) =>
              Effect.succeed<Answer>({ polar: status, products: [] }),
            PolarUnconfigured: () => Effect.succeed(unasked),
            PolarUndecodable: silent,
            PolarUnreachable: silent,
          })
        )
      : unasked;
  return storeReport({ ...answer, productIds, server, token }, keys);
});

export const STORE_STATUS_CACHE_CONTROL =
  "public, s-maxage=60, stale-while-revalidate=30";

const isTransientFailure = (polar: number | null): boolean =>
  polar === 0 || (polar !== null && polar >= 500);

// GET /api/store's answer: cached for 60 seconds at the edge (and inside PolarLive) so public
// traffic cannot spend Polar's organization rate-limit allowance shared with /api/checkout.
// Transient Polar blips answer no-store so the store watch's retry reads fresh.
export const storeStatusResponse = (keys: readonly string[] = OFFERED) =>
  storeStatus(keys).pipe(
    Effect.map((report) =>
      Response.json(report, {
        headers: {
          "Cache-Control": isTransientFailure(report.polar)
            ? "no-store"
            : STORE_STATUS_CACHE_CONTROL,
        },
      })
    )
  );
