import { PRODUCT_SLUGS, STUDIO } from "./catalog.mjs";

// Paid products sell their signed macOS and Windows installers through the store; everything
// else (source, Linux, the release record) stays public on GitHub. studio.json is the one source.
// A Polar checkout sells exactly one product (several products in one checkout make the buyer
// pick one), so the store sells each paid plugin on its own, or the bundle; choosing which
// plugins to install happens in the bundle installer.
export const STORE = STUDIO.store;
export const STORE_PLATFORMS = new Set(STORE.storePlatforms);
export const BUNDLE = "bundle";
export const PAID_SLUGS = PRODUCT_SLUGS.filter((slug) => STUDIO.products[slug].tier === "paid");

export function isStoreDownload(slug, os) {
  return STUDIO.products[slug]?.tier === "paid" && STORE_PLATFORMS.has(os);
}

export function priceOf(key) {
  return key === BUNDLE ? STORE.bundle.price : STUDIO.products[key].price;
}

export function nameOf(key) {
  return key === BUNDLE ? STORE.bundle.name : STUDIO.products[key].name;
}

export function formatPrice(amount) {
  return new Intl.NumberFormat("en-US", {
    style: "currency",
    currency: STORE.currency,
    maximumFractionDigits: 0,
  }).format(amount);
}

// The one thing a Buy link sells: "bundle" or a paid product's slug; anything else is null.
export function parseSelection(searchParams) {
  const item = searchParams.get("item");
  return item === BUNDLE || PAID_SLUGS.includes(item) ? item : null;
}

export function checkoutHref(key) {
  return "/api/checkout?" + new URLSearchParams({ item: key });
}

// POLAR_PRODUCT_IDS maps each store key to its Polar product id, per Vercel environment, so
// Preview can point at the sandbox and Production at the live store with the same code.
export function polarProductIds(env = process.env) {
  try {
    const ids = JSON.parse(env.POLAR_PRODUCT_IDS ?? "{}");
    return ids && typeof ids === "object" ? ids : {};
  } catch {
    return {};
  }
}

export function polarApi(env = process.env) {
  return env.POLAR_SERVER === "production" ? "https://api.polar.sh/v1" : "https://sandbox-api.polar.sh/v1";
}
