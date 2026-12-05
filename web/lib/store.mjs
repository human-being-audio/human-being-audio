import { PRODUCT_SLUGS, STUDIO } from "./catalog.mjs";

// Paid products sell their signed macOS and Windows installers through the store; everything
// else (source, Linux, the release record) stays public on GitHub. studio.json is the one source.
// A Polar checkout sells exactly one product (several products in one checkout make the buyer
// pick one), so the store sells each paid plugin on its own, or the bundle; choosing which
// plugins to install happens in the bundle installer.
//
// The bundle is sold in yearly editions. "All Plugins 2027" is every paid plugin whose
// firstEdition is 2027 or earlier: the catalogue so far plus everything released in 2027. A
// buyer keeps their edition, and updates to every plugin in it, for good. Each edition is its
// own Polar product, keyed "edition-<year>", so the next one can be set up before the year
// turns and goes on sale when studio.json's edition year changes.
const STORE = STUDIO.store;
const STORE_PLATFORMS = new Set(STORE.storePlatforms);
export const BUNDLE = "bundle";
export const EDITION = STORE.bundle.edition;
// Polar keeps every buyer's downloads in its customer portal: the buyer signs in with the email
// they bought with and a code Polar sends, so there is no account here to lose. These live here,
// not in studio.json, because every plug-in's native build reads studio.json.
export const PORTAL = "https://polar.sh/human-being-audio/portal";
export const SUPPORT_EMAIL = "support@humanbeingaudio.com";
export const PAID_SLUGS = PRODUCT_SLUGS.filter((slug) => STUDIO.products[slug].tier === "paid");
export const EDITION_SLUGS = PAID_SLUGS.filter((slug) => STUDIO.products[slug].firstEdition <= EDITION);

export function isStoreDownload(slug, os) {
  return STUDIO.products[slug]?.tier === "paid" && STORE_PLATFORMS.has(os);
}

export function priceOf(key) {
  return key === BUNDLE ? STORE.bundle.price : STUDIO.products[key].price;
}

export function nameOf(key) {
  return key === BUNDLE ? `${STORE.bundle.name} ${EDITION}` : STUDIO.products[key].name;
}

// The key a Buy link's item has in POLAR_PRODUCT_IDS and in analytics: the slug, or the
// edition on sale for "bundle".
export function storeKey(item) {
  return item === BUNDLE ? "edition-" + EDITION : item;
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

// POLAR_PRODUCT_IDS maps each store key (a paid slug or "edition-<year>") to its Polar product
// id, per Vercel environment, so Preview can point at the sandbox and Production at the live
// store with the same code. A malformed map sells nothing, and says so in the deployment's log.
export function polarProductIds(env = process.env) {
  try {
    const ids = JSON.parse(env.POLAR_PRODUCT_IDS ?? "{}");
    return ids && typeof ids === "object" ? ids : {};
  } catch (error) {
    console.error("POLAR_PRODUCT_IDS is not valid JSON, so the store is off: " + error.message);
    return {};
  }
}

// Whether this deployment can sell `item` (a paid slug or "bundle"): it has a store token and a
// Polar product for the item. Until it can, the site doesn't offer the item for sale: a paid
// product's installers that are still on its GitHub release stay linked, as before the store.
export function sellsHere(item, env = process.env) {
  return Boolean(env.POLAR_ACCESS_TOKEN) && Boolean(polarProductIds(env)[storeKey(item)]);
}

// What a product's card offers. `buy` is its checkout link whenever this deployment sells the
// product, whatever GitHub says: a paid product with no release yet, or whose release could not
// be read, still sells. `linked(asset)` says whether the card links one of a release's downloads:
// it has a url, and the store doesn't sell it here.
export function productOffer(product, env = process.env) {
  const sold = product.tier === "paid" && sellsHere(product.slug, env);
  return {
    buy: sold ? checkoutHref(product.slug) : null,
    linked: (asset) => Boolean(asset.url) && !(sold && asset.store),
  };
}

export function polarApi(env = process.env) {
  return env.POLAR_SERVER === "production" ? "https://api.polar.sh/v1" : "https://sandbox-api.polar.sh/v1";
}
