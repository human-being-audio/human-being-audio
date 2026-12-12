import { isIP } from "node:net";

import { isProductSlug, STUDIO } from "./catalog.ts";
import type { StoreEnv, StoreItem } from "./store.ts";
import { BUNDLE, nameOf, polarApi, SUPPORT_EMAIL } from "./store.ts";
import type { Utm } from "./utm.ts";

export interface CheckoutInput {
  productId: string;
  item: string;
  origin: string;
  ip?: string | null;
  nonce?: string | null;
  utm?: Utm | null;
}

export interface PolarCheckout {
  url: string;
  [key: string]: unknown;
}

export interface CompletedOrder {
  product: string | null;
  portal: string | null;
}

export type FetchLike = (
  input: string | URL,
  init?: RequestInit
) => Promise<Response>;

const isRecord = (value: unknown): value is Record<string, unknown> =>
  typeof value === "object" && value !== null;

const isPolarCheckout = (value: unknown): value is PolarCheckout => {
  if (!isRecord(value) || !("url" in value)) {
    return false;
  }
  const { url } = value;
  return typeof url === "string" && url.startsWith("https://");
};

// Every request the site makes to Polar's API goes out with these headers. Polar answers a request
// without Polar-Version at its Current version, which moves on Polar's schedule, so each one pins
// studio.json's store.polarVersion, as factory/release/store.py does.
export const polarHeaders = (env: StoreEnv): Record<string, string> => ({
  Accept: "application/json",
  Authorization: `Bearer ${env.POLAR_ACCESS_TOKEN ?? ""}`,
  "Content-Type": "application/json",
  "Polar-Version": STUDIO.store.polarVersion,
});

// Where Polar's Back link takes a buyer who leaves the checkout: the page that sold the item,
// a paid slug's own page or the home page's bundle offer for "bundle" or its "edition-<year>".
export const returnPath = (item: string): string =>
  item === BUNDLE || item.startsWith("edition-") ? "/#buy" : `/plugins/${item}`;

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

export const buyerCookie = (nonce: string, secure: boolean): string =>
  `${BUYER_COOKIE}=${nonce}; Path=/thanks; Max-Age=86400; HttpOnly; SameSite=Lax${secure ? "; Secure" : ""}`;

// Polar checkout for one store item, what a buyer sees when the store can't take the order, and
// the order /thanks shows when Polar returns the buyer. The visit's utm_* go in the checkout's
// metadata under their own names, which Polar copies to the order, as its checkout links do.
export const createCheckout = async (
  {
    productId,
    item,
    origin,
    ip = null,
    nonce = null,
    utm = null,
  }: CheckoutInput,
  env: StoreEnv = process.env,
  send: FetchLike = fetch
): Promise<PolarCheckout> => {
  const response = await send(`${polarApi(env)}/checkouts/`, {
    body: JSON.stringify({
      ...(ip !== null && ip.length > 0 ? { customer_ip_address: ip } : {}),
      metadata: {
        ...utm,
        item,
        ...(nonce !== null && nonce.length > 0 ? { buyer: nonce } : {}),
      },
      products: [productId],
      return_url: `${origin}${returnPath(item)}`,
      success_url: `${origin}/thanks?checkout_id={CHECKOUT_ID}`,
    }),
    headers: polarHeaders(env),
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

const CHECKOUT_ID =
  /^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$/iu;
const EDITION_KEY = /^edition-(?<year>\d{4})$/u;

const polarJson = async (
  endpointPath: string,
  init: RequestInit,
  env: StoreEnv,
  send: FetchLike
): Promise<unknown> => {
  const response = await send(`${polarApi(env)}${endpointPath}`, {
    ...init,
    headers: polarHeaders(env),
    signal: AbortSignal.timeout(5000),
  });
  if (!response.ok) {
    throw new Error(
      `Polar ${endpointPath.split("/")[1] ?? ""} returned ${response.status}`
    );
  }
  const payload: unknown = await response.json();
  return payload;
};

const errorMessage = (error: unknown): string =>
  error instanceof Error ? error.message : String(error);

// The name a checkout's metadata.item (a store key) has on this site, else Polar's product name.
const boughtName = (checkout: Record<string, unknown>): string | null => {
  const key = isRecord(checkout.metadata) ? checkout.metadata.item : undefined;
  if (typeof key === "string") {
    const edition = EDITION_KEY.exec(key);
    if (edition?.groups?.year !== undefined) {
      return `${STUDIO.store.bundle.name} ${edition.groups.year}`;
    }
    if (isProductSlug(key)) {
      return nameOf(key);
    }
  }
  if (isRecord(checkout.product) && typeof checkout.product.name === "string") {
    return checkout.product.name;
  }
  if (Array.isArray(checkout.products)) {
    const firstProduct: unknown = checkout.products[0];
    if (isRecord(firstProduct) && typeof firstProduct.name === "string") {
      return firstProduct.name;
    }
  }
  return null;
};

// Whether this checkout made its customer, as Polar's own checkout decides before it signs a
// buyer in: Polar files a guest checkout under the existing customer with the same email, so
// paying with someone else's email must not open their portal. The customer is new to this
// checkout when it was created after the checkout, and this checkout's order is its only one.
const newCustomerOf = async (
  checkout: { id: string; customer_id: string; created_at: string },
  env: StoreEnv,
  send: FetchLike
): Promise<boolean> => {
  const query = new URLSearchParams({
    customer_id: checkout.customer_id,
    limit: "2",
  });
  const orders = await polarJson(
    `/orders/?${query}`,
    { method: "GET" },
    env,
    send
  );
  if (
    !isRecord(orders) ||
    !isRecord(orders.pagination) ||
    orders.pagination.total_count !== 1 ||
    !Array.isArray(orders.items) ||
    orders.items.length !== 1
  ) {
    return false;
  }
  const only: unknown = orders.items[0];
  if (
    !isRecord(only) ||
    only.checkout_id !== checkout.id ||
    !isRecord(only.customer) ||
    typeof only.customer.created_at !== "string"
  ) {
    return false;
  }
  return (
    Date.parse(only.customer.created_at) >= Date.parse(checkout.created_at)
  );
};

const isValidUuid = (value: unknown): value is string =>
  typeof value === "string" && CHECKOUT_ID.test(value);

const mintPortalSession = async (
  checkout: { id: string; customer_id: string; created_at: string },
  env: StoreEnv,
  send: FetchLike
): Promise<string | null> => {
  const isNew = await newCustomerOf(checkout, env, send);
  if (!isNew) {
    return null;
  }
  const session = await polarJson(
    "/customer-sessions/",
    {
      body: JSON.stringify({ customer_id: checkout.customer_id }),
      method: "POST",
    },
    env,
    send
  );
  const portal = isRecord(session) ? session.customer_portal_url : undefined;
  return typeof portal === "string" && portal.startsWith("https://")
    ? portal
    : null;
};

// What /thanks shows for ?checkout_id=: `product`, the name of what was bought, and `portal`, a
// customer-portal link that signs the buyer in for an hour, so the downloads open without the
// emailed code. Only the browser that started the checkout (its `nonce`, from BUYER_COOKIE, is
// the checkout's metadata.buyer) learns either. Only a paid checkout still inside its own
// lifetime (Polar's expires_at, a day at most) that made a new customer gets a link: a returning
// customer signs in with the emailed code, as on Polar. Each part is null when Polar can't give
// it (no token, a token without checkouts:read, orders:read or customer_sessions:write, a
// timeout), and the page falls back to the portal's sign-in. The link is never logged.
export const completedOrder = async (
  checkoutId: unknown,
  nonce: unknown,
  env: StoreEnv = process.env,
  send: FetchLike = fetch,
  now: number = Date.now()
): Promise<CompletedOrder> => {
  const none: CompletedOrder = { portal: null, product: null };
  if (
    env.POLAR_ACCESS_TOKEN === undefined ||
    env.POLAR_ACCESS_TOKEN.length === 0 ||
    !isValidUuid(checkoutId) ||
    !isValidUuid(nonce)
  ) {
    return none;
  }
  let checkout: unknown = null;
  try {
    checkout = await polarJson(
      `/checkouts/${checkoutId}`,
      { method: "GET" },
      env,
      send
    );
  } catch (error) {
    console.error(`Thanks page: ${errorMessage(error)}`);
    return none;
  }
  if (
    !isRecord(checkout) ||
    checkout.status !== "succeeded" ||
    !isRecord(checkout.metadata) ||
    checkout.metadata.buyer !== nonce
  ) {
    return none;
  }
  const product = boughtName(checkout);
  if (
    typeof checkout.customer_id !== "string" ||
    checkout.customer_id.length === 0 ||
    typeof checkout.expires_at !== "string" ||
    !(now < Date.parse(checkout.expires_at))
  ) {
    return { portal: null, product };
  }
  try {
    const portal = await mintPortalSession(
      {
        created_at:
          typeof checkout.created_at === "string" ? checkout.created_at : "",
        customer_id: checkout.customer_id,
        id: typeof checkout.id === "string" ? checkout.id : "",
      },
      env,
      send
    );
    return { portal, product };
  } catch (error) {
    console.error(`Thanks page: ${errorMessage(error)}`);
    return { portal: null, product };
  }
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
