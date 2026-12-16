import assert from "node:assert/strict";
import { once } from "node:events";
import { createServer } from "node:http";
import type { IncomingMessage, ServerResponse } from "node:http";
import { test } from "node:test";

import { Layer } from "effect";
import { FetchHttpClient } from "effect/http";

import { STUDIO } from "../lib/catalog.ts";
import { BUNDLE, checkoutHref, isOffered, storeKey } from "../lib/store.ts";
import { analyticsWith } from "../server/analytics.ts";
import { completedOrder, startCheckout } from "../server/checkout.ts";
import { addOptedInBuyers } from "../server/email-list.ts";
import { PolarLive } from "../server/polar.ts";
import { ResendLive } from "../server/resend.ts";
import { storeStatus } from "../server/store-status.ts";
import { environment, runWith } from "./effect.ts";

// Polar answers a request without Polar-Version at its Current version, which moves on Polar's
// schedule. This Polar is a local server: each request the site makes reaches it through the
// runtime's own fetch, and the version is read from the headers that arrived on the socket.

const CHECKOUT = "5f0c7e2a-1b3d-4c5e-8f9a-0b1c2d3e4f5a";
const NONCE = "9a8b7c6d-5e4f-4a3b-9c2d-1e0f9a8b7c6d";
const PORTAL = "https://sandbox.polar.sh/human-being-audio/portal?session=s1";

interface Arrival {
  method: string;
  path: string;
  version: string | undefined;
}

const answerFor = (
  method: string,
  url: URL,
  now: number
): { body: unknown; status: number } => {
  if (method === "POST" && url.pathname === "/v1/checkouts/") {
    return {
      body: { id: "c1", url: "https://sandbox.polar.sh/checkout/c1" },
      status: 201,
    };
  }
  if (url.pathname === `/v1/checkouts/${CHECKOUT}`) {
    return {
      body: {
        created_at: new Date(now - 60_000).toISOString(),
        customer_id: "cust-1",
        expires_at: new Date(now + 3_600_000).toISOString(),
        id: CHECKOUT,
        metadata: { buyer: NONCE, item: BUNDLE },
        product: { name: "All Plugins" },
        status: "succeeded",
        url: `https://sandbox.polar.sh/checkout/${CHECKOUT}`,
      },
      status: 200,
    };
  }
  if (url.pathname === "/v1/orders/" && url.searchParams.has("customer_id")) {
    return {
      body: {
        items: [
          {
            checkout_id: CHECKOUT,
            currency: "usd",
            customer: { created_at: new Date(now).toISOString() },
            metadata: { buyer: NONCE, item: BUNDLE },
            net_amount: 19_900,
            refunded_amount: 0,
            status: "paid",
          },
        ],
        pagination: { max_page: 1, total_count: 1 },
      },
      status: 200,
    };
  }
  if (method === "POST" && url.pathname === "/v1/customer-sessions/") {
    return { body: { customer_portal_url: PORTAL }, status: 201 };
  }
  return {
    body: { items: [], pagination: { max_page: 1, total_count: 0 } },
    status: 200,
  };
};

const listen = async (
  arrivals: Arrival[]
): Promise<{ close: () => void; origin: string }> => {
  const server = createServer(
    (request: IncomingMessage, response: ServerResponse) => {
      const url = new URL(request.url ?? "/", "http://polar.test");
      const version = request.headers["polar-version"];
      arrivals.push({
        method: request.method ?? "",
        path: url.pathname,
        version: typeof version === "string" ? version : undefined,
      });
      request.resume();
      const { body, status } = answerFor(request.method ?? "", url, Date.now());
      response.writeHead(status, { "Content-Type": "application/json" });
      response.end(JSON.stringify(body));
    }
  );
  server.listen(0, "127.0.0.1");
  await once(server, "listening");
  const address = server.address();
  if (address === null || typeof address === "string") {
    throw new Error("The local Polar has no port");
  }
  const { port } = address;
  return {
    close: () => {
      server.closeAllConnections();
      server.close();
    },
    origin: `http://127.0.0.1:${port}`,
  };
};

void test("every request the site makes to Polar arrives pinned to studio.json's API version", async (t) => {
  const arrivals: Arrival[] = [];
  const polar = await listen(arrivals);
  t.after(polar.close);
  const aimedAt = new Set<string>();
  const wire = async (
    input: string | URL | Request,
    init?: RequestInit
  ): Promise<Response> => {
    const url = new URL(input instanceof Request ? input.url : input);
    aimedAt.add(url.origin);
    return await fetch(`${polar.origin}${url.pathname}${url.search}`, init);
  };
  const env = {
    CRON_SECRET: "cron-secret",
    EMAIL_FROM: "Human Being Audio <news@example.test>",
    EMAIL_POSTAL_ADDRESS: "1 Test Street, Testville",
    EMAIL_SIGNING_SECRET: "s".repeat(32),
    POLAR_ACCESS_TOKEN: "polar_oat_test",
    POLAR_PRODUCT_IDS: JSON.stringify({ [storeKey(BUNDLE)]: "prod-1" }),
    RESEND_API_KEY: "re_test",
    RESEND_SEGMENT_ID: "segment-1",
  };
  // The server's own fetch, aimed at the local Polar.
  const layer = Layer.mergeAll(
    PolarLive,
    ResendLive,
    analyticsWith(async () => {
      await Promise.resolve();
    })
  ).pipe(
    Layer.provideMerge(
      Layer.mergeAll(
        FetchHttpClient.layer,
        Layer.succeed(FetchHttpClient.Fetch, wire),
        environment(env)
      )
    )
  );

  const checkout = await runWith(
    layer,
    startCheckout(new Request(`https://example.test${checkoutHref(BUNDLE)}`))
  );
  // While lib/listing.ts hides the paid plug-ins, the bundle's checkout is a 404 that asks Polar nothing.
  assert.equal(
    checkout.headers.get("Location"),
    isOffered(BUNDLE) ? "https://sandbox.polar.sh/checkout/c1" : null
  );
  const order = await runWith(layer, completedOrder(CHECKOUT, NONCE));
  assert.equal(order.portal, PORTAL);
  const report = await runWith(layer, storeStatus([storeKey(BUNDLE)]));
  assert.equal(report.polar, 200);
  // The daily run finds no buyer here, so it asks Resend nothing.
  const buyers = await runWith(
    layer,
    addOptedInBuyers(
      new Request("https://example.test/api/email/buyers", {
        headers: { authorization: "Bearer cron-secret" },
      })
    )
  );
  assert.deepEqual(await buyers.json(), { failed: 0, listed: 0 });

  assert.deepEqual([...aimedAt], ["https://sandbox-api.polar.sh"]);
  assert.deepEqual(
    arrivals.map(({ method, path }) => `${method} ${path}`),
    [
      ...(isOffered(BUNDLE) ? ["POST /v1/checkouts/"] : []),
      `GET /v1/checkouts/${CHECKOUT}`,
      "GET /v1/orders/",
      "POST /v1/customer-sessions/",
      "GET /v1/products/",
      "GET /v1/orders/",
    ]
  );
  for (const arrival of arrivals) {
    assert.equal(
      arrival.version,
      STUDIO.store.polarVersion,
      `${arrival.method} ${arrival.path} reached Polar without Polar-Version ${STUDIO.store.polarVersion}: send every request to Polar through the Polar service (server/polar.ts)`
    );
  }
});
