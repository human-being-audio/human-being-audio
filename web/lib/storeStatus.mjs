import { createHash } from "node:crypto";
import { STUDIO } from "./catalog.mjs";
import { BUNDLE, PAID_SLUGS, polarApi, polarProductIds, storeKey } from "./store.mjs";

// What GET /api/store reports, for the daily store watch (factory/release/store_watch.py) to judge
// against studio.json and the release pipeline's POLAR_BENEFITS: for each item the site offers,
// whether POLAR_PRODUCT_IDS names its Polar product, and what Polar tells this deployment's token
// about that product. Asking Polar is what shows the token still works.
//
// It never says the token or a product id. A benefit appears only as the SHA-256 of its id, enough
// for the watch to match it with POLAR_BENEFITS.
export const OFFERED = [...PAID_SLUGS, BUNDLE].map(storeKey);

const sha256 = (text) => createHash("sha256").update(text).digest("hex");

function facts(product) {
  return {
    is_archived: product.is_archived,
    is_recurring: product.is_recurring,
    prices: product.prices.map(({ amount_type, price_amount, price_currency, is_archived }) => ({
      amount_type,
      price_amount,
      price_currency,
      is_archived,
    })),
    benefits: product.benefits.map(({ id }) => sha256(id)),
  };
}

// `polar` is the status of Polar's answer to one read of every configured product: 0 when Polar
// didn't answer, null when there was nothing to ask or no token to ask with.
export async function storeStatus(env = process.env, send = fetch, keys = OFFERED) {
  const ids = polarProductIds(env);
  const status = {
    server: env.POLAR_SERVER === "production" ? "production" : "sandbox",
    token: Boolean(env.POLAR_ACCESS_TOKEN),
    polar: null,
    items: {},
  };
  const asked = keys.filter((key) => ids[key]);
  let products = new Map();
  if (status.token && asked.length) {
    const query = new URLSearchParams([...asked.map((key) => ["id", ids[key]]), ["limit", "100"]]);
    try {
      const response = await send(polarApi(env) + "/products/?" + query, {
        headers: {
          Authorization: "Bearer " + env.POLAR_ACCESS_TOKEN,
          Accept: "application/json",
          "Polar-Version": STUDIO.store.polarVersion,
        },
        signal: AbortSignal.timeout(8000),
      });
      status.polar = response.status;
      if (response.ok) products = new Map((await response.json()).items.map((product) => [product.id, product]));
    } catch (error) {
      console.error(error);
      status.polar = 0;
    }
  }
  for (const key of keys) {
    const product = ids[key] ? products.get(ids[key]) : undefined;
    status.items[key] = { configured: Boolean(ids[key]), product: product ? facts(product) : null };
  }
  return status;
}
