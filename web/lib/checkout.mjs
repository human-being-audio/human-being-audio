import { nameOf, polarApi } from "./store.mjs";

// Polar checkout for one store item, and what a buyer sees when the store can't take the order.
const POLAR_VERSION = "2026-10";

export async function createCheckout({ productId, item, origin }, env = process.env, send = fetch) {
  const response = await send(polarApi(env) + "/checkouts/", {
    method: "POST",
    headers: {
      Authorization: "Bearer " + env.POLAR_ACCESS_TOKEN,
      "Content-Type": "application/json",
      "Polar-Version": POLAR_VERSION,
    },
    body: JSON.stringify({
      products: [productId],
      success_url: origin + "/thanks?checkout_id={CHECKOUT_ID}",
      metadata: { item },
    }),
    signal: AbortSignal.timeout(8000),
  });
  if (!response.ok) throw new Error("Polar checkout returned " + response.status);
  const checkout = await response.json();
  if (typeof checkout?.url !== "string" || !checkout.url.startsWith("https://")) {
    throw new Error("Polar checkout has no URL");
  }
  return checkout;
}

// What a buyer gets when the store cannot take the order: no product id or token configured
// for this deployment, or Polar refused or timed out. `item` is the slug or "bundle".
export function storeUnavailable(item) {
  // TODO(owner): choose what a buyer sees here. This default is a plain 503 page.
  return new Response(
    `The store can't take orders for ${nameOf(item)} right now. Please try again shortly.`,
    { status: 503, headers: { "Content-Type": "text/plain; charset=utf-8", "Retry-After": "300" } },
  );
}
