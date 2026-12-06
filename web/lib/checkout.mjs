import { isIP } from "node:net";
import { STUDIO } from "./catalog.mjs";
import { BUNDLE, SUPPORT_EMAIL, nameOf, polarApi } from "./store.mjs";

// Polar checkout for one store item, what a buyer sees when the store can't take the order, and
// the order /thanks shows when Polar returns the buyer. Polar's API version is studio.json's
// store.polarVersion, which factory/release/store.py sends too.

function polarHeaders(env) {
  return {
    Authorization: "Bearer " + env.POLAR_ACCESS_TOKEN,
    "Content-Type": "application/json",
    "Polar-Version": STUDIO.store.polarVersion,
  };
}

// Where Polar's Back link takes a buyer who leaves the checkout: the page that sold the item,
// a paid slug's own page or the home page's bundle offer for "bundle" or its "edition-<year>".
export function returnPath(item) {
  return item === BUNDLE || item.startsWith("edition-") ? "/#buy" : "/plugins/" + item;
}

// The buyer's address, which Polar uses for the billing country it fills in, whether tax is
// added or included, and the currency. Vercel's edge sets x-forwarded-for to the client's
// address; without it Polar would see a Vercel data centre. Anything that isn't an address is
// left out, so a malformed header can't make Polar refuse the checkout.
export function buyerIp(headers) {
  const forwarded = headers.get("x-forwarded-for")?.split(",")[0].trim();
  const ip = forwarded || headers.get("x-real-ip")?.trim();
  return ip && isIP(ip) ? ip : null;
}

// The cookie /api/checkout sets on the buyer's browser, holding a random nonce that the checkout's
// metadata carries too. /thanks opens the downloads only for the browser that holds it, so a
// checkout id that leaks (history, a screenshot, analytics) opens nothing. SameSite=Lax still
// sends it on Polar's top-level redirect back to /thanks.
export const BUYER_COOKIE = "hba_buyer";

export function buyerCookie(nonce, secure) {
  return `${BUYER_COOKIE}=${nonce}; Path=/thanks; Max-Age=86400; HttpOnly; SameSite=Lax${secure ? "; Secure" : ""}`;
}

export async function createCheckout({ productId, item, origin, ip = null, nonce = null }, env = process.env, send = fetch) {
  const response = await send(polarApi(env) + "/checkouts/", {
    method: "POST",
    headers: polarHeaders(env),
    body: JSON.stringify({
      products: [productId],
      success_url: origin + "/thanks?checkout_id={CHECKOUT_ID}",
      return_url: origin + returnPath(item),
      ...(ip && { customer_ip_address: ip }),
      metadata: { item, ...(nonce && { buyer: nonce }) },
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

const CHECKOUT_ID = /^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$/i;

async function polarJson(path, init, env, send) {
  const response = await send(polarApi(env) + path, {
    ...init,
    headers: polarHeaders(env),
    signal: AbortSignal.timeout(5000),
  });
  if (!response.ok) throw new Error(`Polar ${path.split("/")[1]} returned ${response.status}`);
  return response.json();
}

// The name a checkout's metadata.item (a store key) has on this site, else Polar's product name.
function boughtName(checkout) {
  const key = checkout.metadata?.item;
  const edition = typeof key === "string" && /^edition-(\d{4})$/.exec(key);
  if (edition) return `${STUDIO.store.bundle.name} ${edition[1]}`;
  if (STUDIO.products[key]) return nameOf(key);
  return checkout.product?.name ?? checkout.products?.[0]?.name ?? null;
}

// Whether this checkout made its customer, as Polar's own checkout decides before it signs a
// buyer in: Polar files a guest checkout under the existing customer with the same email, so
// paying with someone else's email must not open their portal. The customer is new to this
// checkout when it was created after the checkout, and this checkout's order is its only one.
async function newCustomerOf(checkout, env, send) {
  const query = new URLSearchParams({ customer_id: checkout.customer_id, limit: "2" });
  const orders = await polarJson("/orders/?" + query, { method: "GET" }, env, send);
  const only = orders?.pagination?.total_count === 1 && orders.items?.length === 1 ? orders.items[0] : null;
  return (
    only?.checkout_id === checkout.id &&
    Date.parse(only.customer?.created_at) >= Date.parse(checkout.created_at)
  );
}

// What /thanks shows for ?checkout_id=: `product`, the name of what was bought, and `portal`, a
// customer-portal link that signs the buyer in for an hour, so the downloads open without the
// emailed code. Only the browser that started the checkout (its `nonce`, from BUYER_COOKIE, is
// the checkout's metadata.buyer) learns either. Only a paid checkout still inside its own
// lifetime (Polar's expires_at, a day at most) that made a new customer gets a link: a returning
// customer signs in with the emailed code, as on Polar. Each part is null when Polar can't give
// it (no token, a token without checkouts:read, orders:read or customer_sessions:write, a
// timeout), and the page falls back to the portal's sign-in. The link is never logged.
export async function completedOrder(checkoutId, nonce, env = process.env, send = fetch, now = Date.now()) {
  const none = { product: null, portal: null };
  if (!env.POLAR_ACCESS_TOKEN || typeof checkoutId !== "string" || !CHECKOUT_ID.test(checkoutId)) return none;
  if (typeof nonce !== "string" || !CHECKOUT_ID.test(nonce)) return none;
  let checkout;
  try {
    checkout = await polarJson("/checkouts/" + checkoutId, { method: "GET" }, env, send);
  } catch (error) {
    console.error("Thanks page: " + error.message);
    return none;
  }
  if (checkout?.status !== "succeeded" || checkout.metadata?.buyer !== nonce) return none;
  const product = boughtName(checkout);
  if (!checkout.customer_id || !(now < Date.parse(checkout.expires_at))) return { product, portal: null };
  try {
    if (!(await newCustomerOf(checkout, env, send))) return { product, portal: null };
    const session = await polarJson(
      "/customer-sessions/",
      { method: "POST", body: JSON.stringify({ customer_id: checkout.customer_id }) },
      env,
      send,
    );
    const portal = session?.customer_portal_url;
    return { product, portal: typeof portal === "string" && portal.startsWith("https://") ? portal : null };
  } catch (error) {
    console.error("Thanks page: " + error.message);
    return { product, portal: null };
  }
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
