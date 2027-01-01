import { DateTime, Effect, Option } from "effect";

import type { CompletedOrder } from "../lib/checkout.ts";
import {
  boughtName,
  buyerCookie,
  buyerIp,
  buyerNonce,
  checkoutCreate,
  isUuid,
  storeUnavailable,
} from "../lib/checkout.ts";
import { parseSelection, storeKey } from "../lib/store.ts";
import { readUtm } from "../lib/utm.ts";
import { Analytics } from "./analytics.ts";
import type { PolarCheckout, PolarError, PolarOrderPage } from "./polar.ts";
import { Polar } from "./polar.ts";

// GET /api/checkout?item=<paid slug | bundle>: a Polar checkout for that one item and a 303 to it,
// with the cookie that lets /thanks open the downloads in this browser only. Whatever keeps Polar
// from opening the checkout, the buyer gets storeUnavailable's page and nothing is charged.
export const startCheckout = Effect.fn("startCheckout")(function* (
  request: Request
) {
  const url = new URL(request.url);
  const item = parseSelection(url.searchParams);
  if (item === null) {
    return new Response("Not a product sold here", { status: 404 });
  }
  const key = storeKey(item);
  const polar = yield* Polar;
  const productId = polar.store.productIds[key] ?? "";
  if (productId.length === 0 || !polar.store.token) {
    yield* Effect.logError(`Store not configured for ${key}`);
    return storeUnavailable(item);
  }
  const nonce = yield* Effect.sync(buyerNonce);
  const utm = readUtm(url.searchParams);
  const checkout = yield* polar
    .createCheckout(
      checkoutCreate({
        ip: buyerIp(request.headers),
        item: key,
        nonce,
        origin: url.origin,
        productId,
        utm,
      })
    )
    .pipe(
      Effect.tapError((error) =>
        Effect.logError(`No checkout for ${key}`, error)
      ),
      Effect.option
    );
  if (Option.isNone(checkout)) {
    return storeUnavailable(item);
  }
  const analytics = yield* Analytics;
  const source = utm?.utm_source;
  yield* analytics.count(
    "checkout_started",
    source === undefined ? { product: key } : { product: key, source }
  );
  return new Response(null, {
    headers: {
      "Cache-Control": "no-store",
      Location: checkout.value.url,
      "Set-Cookie": buyerCookie(
        checkout.value.id,
        nonce,
        url.protocol === "https:"
      ),
    },
    status: 303,
  });
});

const NOTHING: CompletedOrder = { portal: null, product: null };

const unread = (failure: PolarError) =>
  Effect.logError("Thanks page: the checkout could not be read", failure).pipe(
    Effect.as(NOTHING)
  );

// Whether this checkout made its customer, as Polar's own checkout decides before it signs a
// buyer in: Polar files a guest checkout under the existing customer with the same email, so
// paying with someone else's email must not open their portal. The customer is new to this
// checkout when it was created after the checkout, and this checkout's order is its only one.
const madeItsCustomer = (
  checkout: PolarCheckout,
  { items, pagination }: PolarOrderPage
): boolean => {
  const [only] = items;
  return (
    pagination.total_count === 1 &&
    items.length === 1 &&
    only !== undefined &&
    only.checkout_id === checkout.id &&
    DateTime.isGreaterThanOrEqualTo(
      only.customer.created_at,
      checkout.created_at
    )
  );
};

// A link only for a checkout still inside its own lifetime (Polar's expires_at, a day at most)
// that made a new customer: a returning customer signs in with the emailed code, as on Polar.
const portalOf = Effect.fnUntraced(function* (checkout: PolarCheckout) {
  const customerId = checkout.customer_id ?? "";
  const now = yield* DateTime.now;
  if (
    customerId.length === 0 ||
    !DateTime.isLessThan(now, checkout.expires_at)
  ) {
    return null;
  }
  const polar = yield* Polar;
  const orders = yield* polar.customerOrders(customerId);
  if (!madeItsCustomer(checkout, orders)) {
    return null;
  }
  const session = yield* polar.customerSession(customerId);
  const portal = session.customer_portal_url;
  return portal.startsWith("https://") ? portal : null;
});

// What /thanks shows for ?checkout_id=: `product`, the name of what was bought, and `portal`, a
// customer-portal link that signs the buyer in for an hour, so the downloads open without the
// emailed code. Only the browser that started the checkout (its `nonce`, from BUYER_COOKIE, is
// the checkout's metadata.buyer) learns either, and only for a paid checkout. Each part is null
// when Polar can't give it (no token, a token without checkouts:read, orders:read or
// customer_sessions:write, a timeout), and the page falls back to the portal's sign-in. The link
// is never logged.
export const completedOrder = Effect.fn("completedOrder")(
  function* (checkoutId: unknown, nonce: unknown) {
    if (!isUuid(checkoutId) || !isUuid(nonce)) {
      return NOTHING;
    }
    const polar = yield* Polar;
    const checkout = yield* polar.checkout(checkoutId);
    if (checkout.status !== "succeeded" || checkout.metadata.buyer !== nonce) {
      return NOTHING;
    }
    const product = boughtName(checkout);
    const portal = yield* portalOf(checkout).pipe(
      Effect.catch((error) =>
        Effect.logError("Thanks page: no portal link", error).pipe(
          Effect.as(null)
        )
      )
    );
    return { portal, product };
  },
  Effect.catchTags({
    PolarRefused: unread,
    PolarUnconfigured: () => Effect.succeed(NOTHING),
    PolarUndecodable: unread,
    PolarUnreachable: unread,
  })
);
