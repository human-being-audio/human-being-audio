import { Effect } from "effect";

import type { Sales } from "../lib/store.ts";
import { Polar } from "./polar.ts";

// What this deployment sells, as the Polar service read it from the environment when it started.
export const readSales: Effect.Effect<Sales, never, Polar> = Polar.pipe(
  Effect.map(({ store: { productIds, token } }) => ({ productIds, token }))
);
