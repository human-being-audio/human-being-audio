import assert from "node:assert/strict";
import { once } from "node:events";
import { createServer } from "node:http";
import type { IncomingMessage, ServerResponse } from "node:http";
import { test } from "node:test";

import { STUDIO } from "../lib/catalog.ts";
import { completedOrder, createCheckout } from "../lib/checkout.ts";
import type { FetchLike } from "../lib/checkout.ts";
import { paidOrdersSince } from "../lib/email-list.ts";
import { storeStatus } from "../lib/store-status.ts";
import { BUNDLE, storeKey } from "../lib/store.ts";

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
            customer: { created_at: new Date(now).toISOString() },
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
  const wire: FetchLike = async (input, init) => {
    const url = new URL(String(input));
    aimedAt.add(url.origin);
    return await fetch(`${polar.origin}${url.pathname}${url.search}`, init);
  };
  const env = {
    POLAR_ACCESS_TOKEN: "polar_oat_test",
    POLAR_PRODUCT_IDS: JSON.stringify({ [storeKey(BUNDLE)]: "prod-1" }),
  };

  const checkout = await createCheckout(
    { item: BUNDLE, origin: "https://example.test", productId: "prod-1" },
    env,
    wire
  );
  assert.equal(checkout.url, "https://sandbox.polar.sh/checkout/c1");
  const order = await completedOrder(CHECKOUT, NONCE, env, wire);
  assert.equal(order.portal, PORTAL);
  const report = await storeStatus(env, wire, [storeKey(BUNDLE)]);
  assert.equal(report.polar, 200);
  assert.deepEqual(await paidOrdersSince(new Date(0), env, wire), []);

  assert.deepEqual([...aimedAt], ["https://sandbox-api.polar.sh"]);
  assert.deepEqual(
    arrivals.map(({ method, path }) => `${method} ${path}`),
    [
      "POST /v1/checkouts/",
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
      `${arrival.method} ${arrival.path} reached Polar without Polar-Version ${STUDIO.store.polarVersion}: send polarHeaders(env) from lib/checkout.ts`
    );
  }
});
