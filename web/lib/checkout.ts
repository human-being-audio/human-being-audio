import { isIP } from "node:net";

import { isProductSlug, STUDIO } from "./catalog.ts";
import type { StoreItem } from "./store.ts";
import { BUNDLE, nameOf, SUPPORT_EMAIL } from "./store.ts";
import { pluginPath } from "./structured-data.ts";
import type { Utm } from "./utm.ts";

export interface CheckoutInput {
  productId: string;
  item: string;
  origin: string;
  ip?: string | null;
  nonce?: string | null;
  utm?: Utm | null;
}

// The fields of Polar's POST /v1/checkouts/ the site sends.
export interface CheckoutCreate {
  readonly customer_ip_address?: string;
  readonly metadata: Utm & { readonly item: string; readonly buyer?: string };
  readonly products: readonly string[];
  readonly return_url: string;
  readonly success_url: string;
}

export interface CompletedOrder {
  product: string | null;
  portal: string | null;
}

// What /thanks reads of a checkout to name what was bought.
export interface BoughtCheckout {
  readonly metadata: Readonly<Record<string, unknown>>;
  readonly product?: { readonly name: string } | null | undefined;
  readonly products?: readonly { readonly name: string }[] | undefined;
}

// Where Polar's Back link takes a buyer who leaves the checkout: the page that sold the item,
// a paid slug's own page or the home page's bundle offer for "bundle" or its "edition-<year>".
export const returnPath = (item: string): string =>
  item === BUNDLE || item.startsWith("edition-") ? "/#buy" : pluginPath(item);

// The buyer's address, which Polar uses for the billing country it fills in, whether tax is
// added or included, and the currency. Vercel's edge sets x-forwarded-for to the client's
// address; without it Polar would see a Vercel data centre. Anything that isn't an address is
// left out, so a malformed header can't make Polar refuse the checkout.
export const buyerIp = (headers: Headers): string | null => {
  const forwarded = headers.get("x-forwarded-for")?.split(",")[0]?.trim() ?? "";
  const candidate =
    forwarded.length > 0 ? forwarded : (headers.get("x-real-ip")?.trim() ?? "");
  return candidate.length > 0 && isIP(candidate) !== 0 ? candidate : null;
};

// The cookie /api/checkout sets on the buyer's browser, holding a random nonce that the checkout's
// metadata carries too. /thanks opens the downloads only for the browser that holds it, so a
// checkout id that leaks (history, a screenshot, analytics) opens nothing. SameSite=Lax still
// sends it on Polar's top-level redirect back to /thanks.
export const BUYER_COOKIE = "hba_buyer";

export const buyerCookieName = (id: unknown): string =>
  isUuid(id) ? `${BUYER_COOKIE}_${id.toLowerCase()}` : BUYER_COOKIE;

export const buyerCookie = (
  id: string,
  nonce: string,
  secure: boolean
): string =>
  `${buyerCookieName(id)}=${nonce}; Path=/thanks; Max-Age=86400; HttpOnly; SameSite=Lax${secure ? "; Secure" : ""}`;

// The nonce is a secret, so it comes from the platform's cryptographic generator.
export const buyerNonce = (): string => crypto.randomUUID();

// Polar checkout for one store item. The visit's utm_* go in the checkout's metadata under their
// own names, which Polar copies to the order, as its checkout links do.
export const checkoutCreate = ({
  productId,
  item,
  origin,
  ip = null,
  nonce = null,
  utm = null,
}: CheckoutInput): CheckoutCreate => ({
  ...(ip !== null && ip.length > 0 ? { customer_ip_address: ip } : {}),
  metadata: {
    ...utm,
    item,
    ...(nonce !== null && nonce.length > 0 ? { buyer: nonce } : {}),
  },
  products: [productId],
  return_url: `${origin}${returnPath(item)}`,
  success_url: `${origin}/thanks?checkout_id={CHECKOUT_ID}`,
});

const UUID = /^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$/iu;
const EDITION_KEY = /^edition-(?<year>\d{4})$/u;

// A checkout id from the URL or a nonce from the cookie: anything else never reaches Polar.
export const isUuid = (value: unknown): value is string =>
  typeof value === "string" && UUID.test(value);

// The name a checkout's metadata.item (a store key) has on this site, else Polar's product name.
export const boughtName = (checkout: BoughtCheckout): string | null => {
  const key = checkout.metadata.item;
  if (typeof key === "string") {
    const edition = EDITION_KEY.exec(key);
    if (edition?.groups?.year !== undefined) {
      return `${STUDIO.store.bundle.name} ${edition.groups.year}`;
    }
    if (isProductSlug(key)) {
      return nameOf(key);
    }
  }
  return checkout.product?.name ?? checkout.products?.[0]?.name ?? null;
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
        "Cache-Control": "no-store",
        "Content-Type": "text/plain; charset=utf-8",
        "Retry-After": "300",
      },
      status: 503,
    }
  );
