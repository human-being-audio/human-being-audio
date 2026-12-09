import { track } from "@vercel/analytics/server";

import type { PolarCheckout } from "../../../lib/checkout.ts";
import {
  buyerCookie,
  buyerIp,
  createCheckout,
  storeUnavailable,
} from "../../../lib/checkout.ts";
import {
  parseSelection,
  polarProductIds,
  storeKey,
} from "../../../lib/store.ts";

// GET /api/checkout?item=<paid slug | bundle>: opens a Polar checkout for that one item ("bundle"
// is the All Plugins edition on sale) and redirects the buyer to it. A plain link, so Buy works without JavaScript. Polar is the
// merchant of record: it takes payment, charges tax and delivers the installers. Polar returns
// the buyer to the deployment they bought from, so a Preview's sandbox checkout never lands on
// (and is never counted by) the production site. It passes Polar the buyer's address, which sets
// the billing country, tax display and currency, and the page to go back to.
export const dynamic = "force-dynamic";

export const GET = async (request: Request): Promise<Response> => {
  const url = new URL(request.url);
  const item = parseSelection(url.searchParams);
  if (item === null) {
    return new Response("Not a product sold here", { status: 404 });
  }
  const key = storeKey(item);
  const productId = polarProductIds()[key];
  const token = process.env.POLAR_ACCESS_TOKEN;
  if (
    productId === undefined ||
    productId.length === 0 ||
    token === undefined ||
    token.length === 0
  ) {
    console.error(`Store not configured for ${key}`);
    return storeUnavailable(item);
  }
  const nonce = crypto.randomUUID();
  let checkout: PolarCheckout | null = null;
  try {
    checkout = await createCheckout({
      ip: buyerIp(request.headers),
      item: key,
      nonce,
      origin: url.origin,
      productId,
    });
  } catch (error) {
    console.error(error);
    return storeUnavailable(item);
  }
  // Counting must never block a sale.
  try {
    await track("checkout_started", { product: key });
  } catch (error) {
    console.error(error);
  }
  return new Response(null, {
    headers: {
      "Cache-Control": "no-store",
      Location: checkout.url,
      "Set-Cookie": buyerCookie(nonce, url.protocol === "https:"),
    },
    status: 303,
  });
};
