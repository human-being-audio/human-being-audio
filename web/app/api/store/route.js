import { storeStatus } from "../../../lib/storeStatus.mjs";

// GET /api/store: whether this deployment can sell each item it offers, read fresh from Polar for
// the daily store watch (.github/workflows/store-watch.yml). One Polar read a request, as a Buy
// click is one checkout.
export const dynamic = "force-dynamic";

export async function GET() {
  return Response.json(await storeStatus(), { headers: { "Cache-Control": "no-store" } });
}
