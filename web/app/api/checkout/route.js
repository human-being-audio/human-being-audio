import { track } from "@vercel/analytics/server";
import { STUDIO } from "../../../lib/catalog.mjs";
import { createCheckout, storeUnavailable } from "../../../lib/checkout.mjs";
import { parseSelection, polarProductIds } from "../../../lib/store.mjs";

// GET /api/checkout?item=<paid slug | bundle>: opens a Polar checkout for that one item and
// redirects the buyer to it. A plain link, so Buy works without JavaScript. Polar is the
// merchant of record: it takes payment, charges tax and delivers the installers.
export const dynamic = "force-dynamic";

export async function GET(request) {
  const url = new URL(request.url);
  const item = parseSelection(url.searchParams);
  if (!item) return new Response("Not a product sold here", { status: 404 });
  const productId = polarProductIds()[item];
  if (!productId || !process.env.POLAR_ACCESS_TOKEN) {
    console.error("Store not configured for " + item);
    return storeUnavailable(item);
  }
  let checkout;
  try {
    checkout = await createCheckout({ productId, item, origin: STUDIO.website });
  } catch (error) {
    console.error(error);
    return storeUnavailable(item);
  }
  // Counting must never block a sale.
  await track("checkout_started", { product: item }).catch((error) => console.error(error));
  return Response.redirect(checkout.url, 303);
}
