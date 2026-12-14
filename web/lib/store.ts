import { isProductSlug, PRODUCT_SLUGS, STUDIO } from "./catalog.ts";
import type { Platform, Product, ProductSlug } from "./catalog.ts";

export type StoreEnv = Record<string, string | undefined>;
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
// buyer keeps their edition, and updates to every plugin in it, for good. Each edition is its
// own Polar product, keyed "edition-<year>", so the next one can be set up before the year
// turns and goes on sale when studio.json's edition year changes.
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

export const PAID_SLUGS: ProductSlug[] = PRODUCT_SLUGS.filter(
  (slug) => STUDIO.products[slug].tier === "paid"
);

export const EDITION_SLUGS: ProductSlug[] = PAID_SLUGS.filter((slug) => {
  const meta = STUDIO.products[slug];
  return "firstEdition" in meta && meta.firstEdition <= EDITION;
});

// A paid plug-in in the edition on sale: the only kind whose page offers the bundle.
export const inEdition = (slug: ProductSlug): boolean =>
  EDITION_SLUGS.includes(slug);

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

const PAID_SLUG_SET = new Set<string>(PAID_SLUGS);

// The one thing a Buy link sells: "bundle" or a paid product's slug; anything else is null.
export const parseSelection = (
  searchParams: URLSearchParams
): StoreItem | null => {
  const item = searchParams.get("item");
  if (item === null) {
    return null;
  }
  if (item === BUNDLE) {
    return BUNDLE;
  }
  return isProductSlug(item) && PAID_SLUG_SET.has(item) ? item : null;
};

export const checkoutHref = (key: StoreItem): string =>
  `/api/checkout?${new URLSearchParams({ item: key }).toString()}`;

const isStringRecord = (value: unknown): value is Record<string, string> => {
  if (typeof value !== "object" || value === null || Array.isArray(value)) {
    return false;
  }
  return Object.values(value).every((entry) => typeof entry === "string");
};

// POLAR_PRODUCT_IDS maps each store key (a paid slug or "edition-<year>") to its Polar product
// id, per Vercel environment, so Preview can point at the sandbox and Production at the live
// store with the same code. A malformed map sells nothing, and says so in the deployment's log.
export const polarProductIds = (
  env: StoreEnv = process.env
): Record<string, string> => {
  try {
    const parsed: unknown = JSON.parse(env.POLAR_PRODUCT_IDS ?? "{}");
    return isStringRecord(parsed) ? parsed : {};
  } catch (error) {
    const message = error instanceof Error ? error.message : String(error);
    console.error(
      `POLAR_PRODUCT_IDS is not valid JSON, so the store is off: ${message}`
    );
    return {};
  }
};

// Whether this deployment can sell `item` (a paid slug or "bundle"): it has a store token and a
// Polar product for the item. Until it can, the site doesn't offer the item for sale: a paid
// product's installers that are still on its GitHub release stay linked, as before the store.
export const sellsHere = (
  item: StoreItem,
  env: StoreEnv = process.env
): boolean => {
  const token = env.POLAR_ACCESS_TOKEN;
  const productId = polarProductIds(env)[storeKey(item)];
  return (
    typeof token === "string" &&
    token.length > 0 &&
    typeof productId === "string" &&
    productId.length > 0
  );
};

// What a product's card offers. `buy` and `bundle` are checkout links whenever this deployment
// sells them and either a public release exists or the release feed is temporarily unreachable
// (so a GitHub outage never breaks checkout). A paid product whose feed answered cleanly with no
// release yet suppresses plain Buy links so it never sells as an unannounced pre-order. Only a
// plug-in in the edition on sale offers the bundle.
// `linked(asset)` says whether the card links one of a release's downloads: it has a url, and
// the store doesn't sell it here.
export const productOffer = (
  product: Pick<Product, "slug" | "tier">,
  env: StoreEnv = process.env,
  options: ProductOfferOptions = {}
): ProductOfferResult => {
  const { hasRelease = true, unavailable = false } = options;
  const releasedOrUncertain = hasRelease || unavailable;
  const sold = product.tier === "paid" && sellsHere(product.slug, env);
  const bundleSold = inEdition(product.slug) && sellsHere(BUNDLE, env);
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

export const polarApi = (env: StoreEnv = process.env): string =>
  POLAR_API[env.POLAR_SERVER === "production" ? "production" : "sandbox"];

export type FetchLike = (
  input: string | URL,
  init?: RequestInit
) => Promise<Response>;

// Every request the email list makes to Polar's API goes out with these headers. Polar answers a
// request without Polar-Version at its Current version, which moves on Polar's schedule, so each
// one pins studio.json's store.polarVersion, as server/polar.ts and factory/release/store.py do.
export const polarHeaders = (env: StoreEnv): Record<string, string> => ({
  Accept: "application/json",
  Authorization: `Bearer ${env.POLAR_ACCESS_TOKEN ?? ""}`,
  "Content-Type": "application/json",
  "Polar-Version": STUDIO.store.polarVersion,
});
