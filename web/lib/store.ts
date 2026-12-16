import {
  isProductSlug,
  PRODUCT_SLUGS,
  RELEASED_SLUGS,
  STUDIO,
} from "./catalog.ts";
import type { Platform, Product, ProductSlug } from "./catalog.ts";

export type BundleKey = "bundle";
export type StoreItem = ProductSlug | BundleKey;

export interface DownloadOfferAsset {
  url?: string;
  store?: boolean;
}

export interface BundleSummary {
  readonly count: number;
  readonly perPlugin: number;
  readonly price: number;
  readonly savings: number;
  readonly separateTotal: number;
  readonly slugs: readonly ProductSlug[];
}

export interface ProductOfferOptions {
  readonly hasRelease?: boolean;
  readonly unavailable?: boolean;
}

export interface ProductOfferResult {
  bundle: string | null;
  buy: string | null;
  linked: (asset: DownloadOfferAsset) => boolean;
}

// Paid products sell their signed macOS, Windows and Linux installers through the store; the
// source and the release record stay public on GitHub. studio.json is the one source.
// A Polar checkout sells exactly one product (several products in one checkout make the buyer
// pick one), so the store sells each paid plugin on its own, or the bundle; choosing which
// plugins to install happens in the bundle installer.
//
// The bundle is sold in yearly editions. "All Plugins 2027" is every paid plugin whose
// firstEdition is 2027 or earlier: the catalogue so far plus everything released in 2027. A
// buyer keeps their edition, and every update released to the plugins in it, for good. Each
// edition is its own Polar product, keyed "edition-<year>", so the next one can be set up
// before the year turns and goes on sale when studio.json's edition year changes.
const STORE = STUDIO.store;
const STORE_PLATFORMS = new Set<string>(STORE.storePlatforms);
export const BUNDLE: BundleKey = "bundle";
export const EDITION = STORE.bundle.edition;

// Polar keeps every buyer's downloads in its customer portal: the buyer signs in with the email
// they bought with and a code Polar sends, so there is no account here to lose. These live here,
// not in studio.json, because every plug-in's native build reads studio.json.
export const PORTAL = "https://polar.sh/human-being-audio/portal";
export const SUPPORT_EMAIL = "support@humanbeingaudio.com";
// How long the code crediting single plug-ins towards the bundle works: the one
// factory/release/store.py credit creates.
export const CREDIT_DAYS = 30;

const isPaid = (slug: ProductSlug): boolean =>
  STUDIO.products[slug].tier === "paid";

// The paid plug-ins the site lists and sells: none while lib/listing.ts hides them.
export const PAID_SLUGS: ProductSlug[] = PRODUCT_SLUGS.filter(isPaid);
const PAID_SLUG_SET = new Set<string>(PAID_SLUGS);

export const EDITION_SLUGS: ProductSlug[] = PAID_SLUGS.filter((slug) => {
  const meta = STUDIO.products[slug];
  return "firstEdition" in meta && meta.firstEdition <= EDITION;
});

// A paid plug-in in the edition on sale: the only kind whose page offers the bundle.
export const inEdition = (slug: ProductSlug): boolean =>
  EDITION_SLUGS.includes(slug);

// Whether the site offers `item` for sale at all: a paid plug-in it lists, or the bundle while it
// lists a plug-in in the edition on sale.
export const isOffered = (item: StoreItem): boolean =>
  item === BUNDLE ? EDITION_SLUGS.length > 0 : PAID_SLUG_SET.has(item);

export const bundleSummary = (): BundleSummary => {
  const separateTotal = EDITION_SLUGS.reduce(
    (sum, slug) => sum + priceOf(slug),
    0
  );
  const price = priceOf(BUNDLE);
  return {
    count: EDITION_SLUGS.length,
    perPlugin: price / Math.max(1, EDITION_SLUGS.length),
    price,
    savings: Math.max(0, separateTotal - price),
    separateTotal,
    slugs: EDITION_SLUGS,
  };
};

export const isStoreDownload = (slug: ProductSlug, os: Platform): boolean =>
  STUDIO.products[slug].tier === "paid" && STORE_PLATFORMS.has(os);

export const priceOf = (key: StoreItem): number => {
  if (key === BUNDLE) {
    return STORE.bundle.price;
  }
  const meta = STUDIO.products[key];
  return "price" in meta ? meta.price : 0;
};

// What one paid plug-in costs, read from the whole catalogue so the terms can quote it whether or
// not the site lists one: tests/store.test.ts holds every paid plug-in to the one price.
const firstPaid = RELEASED_SLUGS.find(isPaid);
if (firstPaid === undefined) {
  throw new Error(
    "studio.json has no released paid plug-in, so the site can't say what one costs"
  );
}
export const PLUGIN_PRICE: number = priceOf(firstPaid);

export const nameOf = (key: StoreItem): string =>
  key === BUNDLE
    ? `${STORE.bundle.name} ${EDITION}`
    : STUDIO.products[key].name;

// The key a Buy link's item has in POLAR_PRODUCT_IDS and in analytics: the slug, or the
// edition on sale for "bundle".
export const storeKey = (item: StoreItem): string =>
  item === BUNDLE ? `edition-${EDITION}` : item;

export const formatPrice = (amount: number): string =>
  new Intl.NumberFormat("en-US", {
    currency: STORE.currency,
    maximumFractionDigits: 0,
    style: "currency",
  }).format(amount);

export const formatCents = (amount: number): string =>
  new Intl.NumberFormat("en-US", {
    currency: STORE.currency,
    maximumFractionDigits: 2,
    minimumFractionDigits: 2,
    style: "currency",
  }).format(amount);

// What the bundle is worth against its plug-ins bought one by one, as every offer of it says.
export const bundleValue = (): string => {
  const { count, perPlugin, price, separateTotal } = bundleSummary();
  return `${count} paid plugins for ${formatPrice(price)}, about ${formatCents(perPlugin)} each, against ${formatPrice(separateTotal)} bought one by one`;
};

// The one thing a Buy link sells: "bundle" or a paid product's slug, while the site offers it;
// anything else is null.
export const parseSelection = (
  searchParams: URLSearchParams
): StoreItem | null => {
  const item = searchParams.get("item");
  if (item === null) {
    return null;
  }
  if (item === BUNDLE) {
    return isOffered(BUNDLE) ? BUNDLE : null;
  }
  return isProductSlug(item) && isOffered(item) ? item : null;
};

export const checkoutHref = (key: StoreItem): string =>
  `/api/checkout?${new URLSearchParams({ item: key }).toString()}`;

// What this deployment sells: whether it has a store token (POLAR_ACCESS_TOKEN), and the Polar
// product of each store key, a paid slug or "edition-<year>" (POLAR_PRODUCT_IDS). server/config.ts
// reads both once; a page gets them with run(readSales) and passes them down.
export interface Sales {
  readonly token: boolean;
  readonly productIds: Readonly<Record<string, string>>;
}

// Whether this deployment can sell `item` (a paid slug or "bundle"): the site offers it, and the
// deployment has a store token and a Polar product for it. Until it can, the site doesn't offer
// the item for sale: a paid product's installers that are still on its GitHub release stay
// linked, as before the store.
export const sellsHere = (item: StoreItem, sales: Sales): boolean =>
  isOffered(item) &&
  sales.token &&
  (sales.productIds[storeKey(item)] ?? "").length > 0;

// What a product's card offers. `buy` and `bundle` are checkout links whenever this deployment
// sells them and either a public release exists or the release feed is temporarily unreachable
// (so a GitHub outage never breaks checkout). A paid product whose feed answered cleanly with no
// release yet suppresses plain Buy links so it never sells as an unannounced pre-order. Only a
// plug-in in the edition on sale offers the bundle.
// `linked(asset)` says whether the card links one of a release's downloads: it has a url, and
// the store doesn't sell it here.
export const productOffer = (
  product: Pick<Product, "slug" | "tier">,
  sales: Sales,
  options: ProductOfferOptions = {}
): ProductOfferResult => {
  const { hasRelease = true, unavailable = false } = options;
  const releasedOrUncertain = hasRelease || unavailable;
  const sold = product.tier === "paid" && sellsHere(product.slug, sales);
  const bundleSold = inEdition(product.slug) && sellsHere(BUNDLE, sales);
  return {
    bundle: bundleSold && releasedOrUncertain ? checkoutHref(BUNDLE) : null,
    buy: sold && releasedOrUncertain ? checkoutHref(product.slug) : null,
    linked: (asset: DownloadOfferAsset) =>
      typeof asset.url === "string" &&
      asset.url.length > 0 &&
      !(sold && asset.store === true),
  };
};

export const POLAR_API = {
  production: "https://api.polar.sh/v1",
  sandbox: "https://sandbox-api.polar.sh/v1",
} as const;
