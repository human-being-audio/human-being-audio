import { route } from "../../../server/runtime.ts";
import { storeStatusResponse } from "../../../server/store-status.ts";

// GET /api/store: whether this deployment can sell each item it offers, read from Polar for the
// daily store watch (.github/workflows/store-watch.yml) and live release verification. Cached for
// 60 seconds at the edge and inside PolarLive so public traffic cannot exhaust Polar's 500 req/min
// organization allowance shared with /api/checkout.
export const dynamic = "force-dynamic";

export const GET = route("GET /api/store", () => storeStatusResponse());
