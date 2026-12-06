import { STUDIO } from "./catalog.ts";
import type { StoreEnv, StoreItem } from "./store.ts";
import { nameOf, polarApi, SUPPORT_EMAIL } from "./store.ts";

export interface CheckoutInput {
  productId: string;
  item: string;
  origin: string;
}

export interface PolarCheckout {
  url: string;
  [key: string]: unknown;
}

export type FetchLike = (
  input: string | URL,
  init?: RequestInit
) => Promise<Response>;

const isPolarCheckout = (value: unknown): value is PolarCheckout => {
  if (typeof value !== "object" || value === null || !("url" in value)) {
    return false;
  }
  const { url } = value;
  return typeof url === "string" && url.startsWith("https://");
};

// Polar checkout for one store item, and what a buyer sees when the store can't take the order.
// Polar's API version is studio.json's store.polarVersion, which factory/release/store.py sends too.
export const createCheckout = async (
  { productId, item, origin }: CheckoutInput,
  env: StoreEnv = process.env,
  send: FetchLike = fetch
): Promise<PolarCheckout> => {
  const response = await send(`${polarApi(env)}/checkouts/`, {
    body: JSON.stringify({
      metadata: { item },
      products: [productId],
      success_url: `${origin}/thanks?checkout_id={CHECKOUT_ID}`,
    }),
    headers: {
      Authorization: `Bearer ${env.POLAR_ACCESS_TOKEN ?? ""}`,
      "Content-Type": "application/json",
      "Polar-Version": STUDIO.store.polarVersion,
    },
    method: "POST",
    signal: AbortSignal.timeout(8000),
  });
  if (!response.ok) {
    // Polar's answer (a 422's validation detail, say) is what makes a refusal diagnosable.
    let detail = "";
    try {
      detail = await response.text();
    } catch {
      detail = "";
    }
    throw new Error(
      `Polar checkout returned ${response.status}: ${detail.slice(0, 500)}`
    );
  }
  const checkout: unknown = await response.json();
  if (!isPolarCheckout(checkout)) {
    throw new Error("Polar checkout has no URL");
  }
  return checkout;
};

// What a buyer gets when the store cannot take the order: no product id or token configured
// for this deployment, or Polar refused or timed out. `item` is the slug or "bundle". Plain text
// and a 503, so it works without the site's pages and says plainly that nothing was charged.
export const storeUnavailable = (item: StoreItem): Response =>
  new Response(
    `${[
      `The store can't take orders for ${nameOf(item)} right now, and nothing was charged.`,
      `Please try again in a few minutes: ${STUDIO.website}`,
      `If it still fails, write to ${SUPPORT_EMAIL} and we'll sort it out.`,
      "",
      `The source code is free on GitHub: ${STUDIO.repository}`,
    ].join("\n")}\n`,
    {
      headers: {
        "Content-Type": "text/plain; charset=utf-8",
        "Retry-After": "300",
      },
      status: 503,
    }
  );
