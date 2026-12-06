import { storeStatus } from "../../../lib/store-status.ts";

// GET /api/store: whether this deployment can sell each item it offers, read fresh from Polar for
// the daily store watch (.github/workflows/store-watch.yml). One Polar read a request, as a Buy
// click is one checkout.
export const dynamic = "force-dynamic";

export const GET = async (): Promise<Response> =>
  Response.json(await storeStatus(), {
    headers: { "Cache-Control": "no-store" },
  });
