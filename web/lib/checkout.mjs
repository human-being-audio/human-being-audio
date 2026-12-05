import { STUDIO } from "./catalog.mjs";
import { SUPPORT_EMAIL, nameOf, polarApi } from "./store.mjs";

// Polar checkout for one store item, and what a buyer sees when the store can't take the order.
// Polar's API version is studio.json's store.polarVersion, which factory/release/store.py sends too.

export async function createCheckout({ productId, item, origin }, env = process.env, send = fetch) {
  const response = await send(polarApi(env) + "/checkouts/", {
    method: "POST",
    headers: {
      Authorization: "Bearer " + env.POLAR_ACCESS_TOKEN,
      "Content-Type": "application/json",
      "Polar-Version": STUDIO.store.polarVersion,
    },
    body: JSON.stringify({
      products: [productId],
      success_url: origin + "/thanks?checkout_id={CHECKOUT_ID}",
      metadata: { item },
    }),
    signal: AbortSignal.timeout(8000),
  });
  if (!response.ok) {
    // Polar's answer (a 422's validation detail, say) is what makes a refusal diagnosable.
    const detail = await response.text().catch(() => "");
    throw new Error(`Polar checkout returned ${response.status}: ${detail.slice(0, 500)}`);
  }
  const checkout = await response.json();
  if (typeof checkout?.url !== "string" || !checkout.url.startsWith("https://")) {
    throw new Error("Polar checkout has no URL");
  }
  return checkout;
}

// What a buyer gets when the store cannot take the order: no product id or token configured
// for this deployment, or Polar refused or timed out. `item` is the slug or "bundle". Plain text
// and a 503, so it works without the site's pages and says plainly that nothing was charged.
export function storeUnavailable(item) {
  return new Response(
    [
      `The store can't take orders for ${nameOf(item)} right now, and nothing was charged.`,
      `Please try again in a few minutes: ${STUDIO.website}`,
      `If it still fails, write to ${SUPPORT_EMAIL} and we'll sort it out.`,
      ``,
      `The source code is free on GitHub: ${STUDIO.repository}`,
    ].join("\n") + "\n",
    { status: 503, headers: { "Content-Type": "text/plain; charset=utf-8", "Retry-After": "300" } },
  );
}
