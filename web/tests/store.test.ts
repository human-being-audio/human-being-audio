import assert from "node:assert/strict";
import { readdirSync, readFileSync } from "node:fs";
import path from "node:path";
import { test } from "node:test";

import robots from "../app/robots.ts";
import { PRODUCT_SLUGS, PRODUCTS_BY_SLUG, STUDIO } from "../lib/catalog.ts";
import { createCheckout, storeUnavailable } from "../lib/checkout.ts";
import {
  BUNDLE,
  checkoutHref,
  EDITION,
  EDITION_SLUGS,
  isStoreDownload,
  nameOf,
  PAID_SLUGS,
  parseSelection,
  polarApi,
  polarProductIds,
  PORTAL,
  productOffer,
  sellsHere,
  storeKey,
  SUPPORT_EMAIL,
} from "../lib/store.ts";

const isRecord = (value: unknown): value is Record<string, unknown> =>
  typeof value === "object" && value !== null;

const noop = (): void => {
  // Intentional silence for console mocks.
};

const readSelectionHref = (href: string) =>
  parseSelection(new URL(href, STUDIO.website).searchParams);

const free = PRODUCT_SLUGS.filter(
  (slug) => STUDIO.products[slug].tier === "free"
);

void test("studio.json splits the catalogue into a free tier and priced paid products", () => {
  assert.ok(free.length > 0 && PAID_SLUGS.length > 0);
  assert.equal(free.length + PAID_SLUGS.length, PRODUCT_SLUGS.length);
  for (const slug of PAID_SLUGS) {
    const product = PRODUCTS_BY_SLUG[slug];
    assert.equal(product.tier, "paid", slug);
    if (product.tier === "paid") {
      assert.ok(product.price > 0, slug);
    }
  }
  assert.ok(STUDIO.store.bundle.price > 0);
});

void test("every paid plugin names the first All Plugins edition that includes it", () => {
  assert.ok(Number.isInteger(EDITION) && EDITION >= 2027);
  for (const slug of PAID_SLUGS) {
    const product = PRODUCTS_BY_SLUG[slug];
    assert.equal(product.tier, "paid", slug);
    if (product.tier === "paid") {
      assert.ok(Number.isInteger(product.firstEdition), slug);
    }
  }
  for (const slug of free) {
    assert.equal(PRODUCTS_BY_SLUG[slug].tier, "free", slug);
  }
  assert.ok(EDITION_SLUGS.length > 0);
  for (const slug of PAID_SLUGS) {
    const product = PRODUCTS_BY_SLUG[slug];
    if (product.tier === "paid") {
      assert.equal(
        EDITION_SLUGS.includes(slug),
        product.firstEdition <= EDITION,
        slug
      );
    }
  }
});

void test("buyers find their downloads in Polar's portal and write to the studio's own address", () => {
  assert.match(
    PORTAL,
    /^https:\/\/polar\.sh\/[a-z0-9-]+\/portal$/u,
    "PORTAL is the live store's customer portal on polar.sh"
  );
  assert.ok(
    SUPPORT_EMAIL.endsWith(`@${new URL(STUDIO.website).hostname}`),
    "SUPPORT_EMAIL is an address at the website's own domain, which the studio controls"
  );
});

void test("the bundle sells as the edition on sale, keyed by its year", () => {
  assert.equal(storeKey(BUNDLE), `edition-${EDITION}`);
  assert.equal(nameOf(BUNDLE), `${STUDIO.store.bundle.name} ${EDITION}`);
  for (const slug of PAID_SLUGS) {
    assert.equal(storeKey(slug), slug);
  }
});

void test("every installer of a paid product, and only of a paid product, comes from the store", () => {
  for (const slug of PRODUCT_SLUGS) {
    const paid = STUDIO.products[slug].tier === "paid";
    for (const os of ["macos", "windows", "linux"] as const) {
      assert.equal(isStoreDownload(slug, os), paid, `${slug} ${os}`);
    }
  }
});

void test("a Buy link names one paid product or the bundle, and nothing else is sold", () => {
  for (const key of [...PAID_SLUGS, BUNDLE]) {
    assert.equal(readSelectionHref(checkoutHref(key)), key);
  }
  const [firstFree] = free;
  assert.ok(firstFree !== undefined);
  assert.equal(readSelectionHref(`/api/checkout?item=${firstFree}`), null);
  assert.equal(readSelectionHref("/api/checkout?item=nope"), null);
  assert.equal(readSelectionHref("/api/checkout"), null);
});

void test("store configuration defaults to the sandbox and logs a bad product map", (t) => {
  const logged = t.mock.method(console, "error", noop);
  assert.equal(polarApi({}), "https://sandbox-api.polar.sh/v1");
  assert.equal(
    polarApi({ POLAR_SERVER: "production" }),
    "https://api.polar.sh/v1"
  );
  assert.deepEqual(
    polarProductIds({ POLAR_PRODUCT_IDS: '{"edition-2027":"p1"}' }),
    { "edition-2027": "p1" }
  );
  assert.equal(logged.mock.callCount(), 0);
  assert.deepEqual(polarProductIds({ POLAR_PRODUCT_IDS: "{not json" }), {});
  assert.equal(logged.mock.callCount(), 1);
  assert.match(
    String(logged.mock.calls[0]?.arguments[0]),
    /POLAR_PRODUCT_IDS/u
  );
});

void test("a deployment sells only what its store has a product and a token for", (t) => {
  t.mock.method(console, "error", noop);
  const [paid, secondPaid] = PAID_SLUGS;
  assert.ok(paid !== undefined && secondPaid !== undefined);
  const ids = JSON.stringify({ [paid]: "p1", [storeKey(BUNDLE)]: "p2" });
  assert.equal(sellsHere(paid, {}), false);
  assert.equal(sellsHere(paid, { POLAR_PRODUCT_IDS: ids }), false);
  assert.equal(sellsHere(paid, { POLAR_ACCESS_TOKEN: "t" }), false);
  assert.equal(
    sellsHere(paid, { POLAR_ACCESS_TOKEN: "t", POLAR_PRODUCT_IDS: ids }),
    true
  );
  assert.equal(
    sellsHere(BUNDLE, { POLAR_ACCESS_TOKEN: "t", POLAR_PRODUCT_IDS: ids }),
    true
  );
  assert.equal(
    sellsHere(secondPaid, { POLAR_ACCESS_TOKEN: "t", POLAR_PRODUCT_IDS: ids }),
    false
  );
  assert.equal(
    sellsHere(BUNDLE, {
      POLAR_ACCESS_TOKEN: "t",
      POLAR_PRODUCT_IDS: "{not json",
    }),
    false
  );
});

void test("a sold product's card offers Buy with or without a GitHub release", () => {
  const [firstPaid] = PAID_SLUGS;
  const [firstFree] = free;
  assert.ok(firstPaid !== undefined && firstFree !== undefined);
  const product = PRODUCTS_BY_SLUG[firstPaid];
  const env = {
    POLAR_ACCESS_TOKEN: "t",
    POLAR_PRODUCT_IDS: JSON.stringify({ [product.slug]: "p1" }),
  };
  const installer = {
    os: "macos" as const,
    store: true,
    url: "https://github.com/a.pkg",
  };
  const archive = {
    os: "linux" as const,
    store: true,
    url: "https://github.com/a.tar.gz",
  };
  const sold = productOffer(product, env);
  // The offer takes no release: Buy can't depend on GitHub's answer.
  assert.equal(sold.buy, checkoutHref(product.slug));
  assert.equal(sold.linked(installer), false);
  assert.equal(sold.linked(archive), false);
  assert.equal(sold.linked({ store: true }), false);
  const unsold = productOffer(product, {});
  assert.equal(unsold.buy, null);
  assert.equal(unsold.linked(installer), true);
  assert.equal(unsold.linked(archive), true);
  assert.equal(unsold.linked({ store: true }), false);
  const freeProduct = PRODUCTS_BY_SLUG[firstFree];
  const freeEnv = {
    POLAR_ACCESS_TOKEN: "t",
    POLAR_PRODUCT_IDS: JSON.stringify({ [firstFree]: "p2" }),
  };
  assert.equal(productOffer(freeProduct, freeEnv).buy, null);
  assert.equal(
    productOffer(freeProduct, freeEnv).linked({
      url: "https://github.com/b.tar.gz",
    }),
    true
  );
});

void test("crawlers stay off Buy links: every one is nofollow and robots.txt disallows /api/", () => {
  const app = new URL("../app/", import.meta.url);
  const buys = readdirSync(app, { encoding: "utf-8", recursive: true })
    .filter((file) => file.endsWith(".tsx"))
    .flatMap((file) =>
      [
        ...readFileSync(new URL(file, app), "utf-8").matchAll(/<a\b[^>]*>/gu),
      ].map(([tag]) => ({ file: file.split(path.sep).join("/"), tag }))
    )
    .filter(({ tag }) => tag.includes('data-track="buy"'));
  // The bundle on the catalogue, and a plug-in page's offer and buy bar.
  assert.deepEqual([...new Set(buys.map(({ file }) => file))].toSorted(), [
    "page.tsx",
    "plugins/[slug]/page.tsx",
    "plugins/product-offer.tsx",
  ]);
  for (const { file, tag } of buys) {
    assert.match(tag, /rel="nofollow"/u, file);
  }
  const rules = [robots().rules].flat();
  assert.ok(
    rules.some(
      (rule) =>
        rule.userAgent === "*" && [rule.disallow].flat().includes("/api/")
    )
  );
  assert.ok(checkoutHref(BUNDLE).startsWith("/api/"));
});

void test("a checkout is one product, versioned, and returns Polar's hosted URL", async () => {
  const seen: { url: string; init: RequestInit | undefined; body: unknown }[] =
    [];
  const checkout = await createCheckout(
    { item: BUNDLE, origin: "https://example.test", productId: "prod-1" },
    { POLAR_ACCESS_TOKEN: "polar_oat_test" },
    async (url, init) => {
      seen.push({
        body:
          typeof init?.body === "string"
            ? (JSON.parse(init.body) as unknown)
            : null,
        init,
        url: String(url),
      });
      return await Promise.resolve(
        Response.json(
          { id: "c1", url: "https://sandbox.polar.sh/checkout/c1" },
          { status: 201 }
        )
      );
    }
  );
  assert.equal(checkout.url, "https://sandbox.polar.sh/checkout/c1");
  const [firstSeen] = seen;
  assert.ok(firstSeen !== undefined);
  assert.equal(firstSeen.url, "https://sandbox-api.polar.sh/v1/checkouts/");
  const headers = new Headers(firstSeen.init?.headers);
  assert.equal(headers.get("Authorization"), "Bearer polar_oat_test");
  // Polar's API version comes from the catalogue, which factory/release/store.py reads too.
  assert.match(STUDIO.store.polarVersion, /^\d{4}-\d{2}$/u);
  assert.equal(headers.get("Polar-Version"), STUDIO.store.polarVersion);
  assert.ok(isRecord(firstSeen.body));
  assert.deepEqual(firstSeen.body.products, ["prod-1"]);
  assert.equal(
    firstSeen.body.success_url,
    "https://example.test/thanks?checkout_id={CHECKOUT_ID}"
  );
  assert.deepEqual(firstSeen.body.metadata, { item: BUNDLE });
});

void test("a refused or malformed checkout is an error, never a redirect", async () => {
  const input = {
    item: BUNDLE,
    origin: "https://example.test",
    productId: "p",
  };
  const env = { POLAR_ACCESS_TOKEN: "t" };
  await assert.rejects(
    createCheckout(
      input,
      env,
      async () => await Promise.resolve(new Response("no", { status: 422 }))
    ),
    /422: no$/u
  );
  await assert.rejects(
    createCheckout(
      input,
      env,
      async () =>
        await Promise.resolve(Response.json({ url: "http://insecure" }))
    ),
    /no URL/u
  );
});

void test("a refused checkout keeps Polar's reason, cut short", async () => {
  const input = {
    item: BUNDLE,
    origin: "https://example.test",
    productId: "p",
  };
  const env = { POLAR_ACCESS_TOKEN: "t" };
  const detail = {
    detail: [
      {
        loc: ["body", "products", 0],
        msg: "Product does not exist.",
        type: "value_error",
      },
    ],
  };
  await assert.rejects(
    createCheckout(
      input,
      env,
      async () => await Promise.resolve(Response.json(detail, { status: 422 }))
    ),
    (error: unknown) =>
      error instanceof Error &&
      error.message.startsWith("Polar checkout returned 422: ") &&
      error.message.includes("Product does not exist.")
  );
  await assert.rejects(
    createCheckout(
      input,
      env,
      async () =>
        await Promise.resolve(new Response("x".repeat(5000), { status: 500 }))
    ),
    (error: unknown) => error instanceof Error && error.message.length < 600
  );
});

void test("a checkout returns the buyer to the deployment they bought from", async (t) => {
  const [slug] = PAID_SLUGS;
  assert.ok(slug !== undefined);
  const env = {
    POLAR_ACCESS_TOKEN: "polar_oat_test",
    POLAR_PRODUCT_IDS: JSON.stringify({ [slug]: "prod-1" }),
    VERCEL_WEB_ANALYTICS_DISABLE_LOGS: "1",
  };
  const saved = Object.fromEntries(
    Object.keys(env).map((key) => [key, process.env[key]])
  );
  t.after(() => {
    for (const [key, value] of Object.entries(saved)) {
      if (value === undefined) {
        Reflect.deleteProperty(process.env, key);
      } else {
        process.env[key] = value;
      }
    }
  });
  Object.assign(process.env, env);
  // Analytics has no Vercel endpoint here.
  t.mock.method(console, "log", noop);
  let body: unknown = null;
  t.mock.method(
    globalThis,
    "fetch",
    async (_url: string | URL | Request, init?: RequestInit) => {
      body = typeof init?.body === "string" ? JSON.parse(init.body) : null;
      return await Promise.resolve(
        Response.json(
          { id: "c1", url: "https://sandbox.polar.sh/checkout/c1" },
          { status: 201 }
        )
      );
    }
  );
  const { GET } = await import("../app/api/checkout/route.ts");
  const preview = "https://studio-git-branch.vercel.app";
  const response = await GET(new Request(`${preview}${checkoutHref(slug)}`));
  assert.equal(response.status, 303);
  assert.equal(
    response.headers.get("Location"),
    "https://sandbox.polar.sh/checkout/c1"
  );
  assert.ok(isRecord(body) && typeof body.success_url === "string");
  assert.equal(body.success_url, `${preview}/thanks?checkout_id={CHECKOUT_ID}`);
  assert.notEqual(
    new URL(body.success_url).origin,
    new URL(STUDIO.website).origin
  );
});

void test("when the store can't take an order the buyer gets an answer, not a crash", async () => {
  const [firstPaid] = PAID_SLUGS;
  assert.ok(firstPaid !== undefined);
  const response = storeUnavailable(firstPaid);
  assert.ok(response instanceof Response);
  assert.equal(response.status, 503);
  assert.equal(response.headers.get("Retry-After"), "300");
  const text = await response.text();
  assert.match(text, new RegExp(STUDIO.products[firstPaid].name, "u"));
  assert.match(text, /nothing was charged/u);
  assert.ok(
    text.includes(SUPPORT_EMAIL),
    "a buyer the store can't serve learns where to write"
  );
  assert.ok(text.includes(STUDIO.repository));
  assert.match(
    await storeUnavailable(BUNDLE).text(),
    new RegExp(nameOf(BUNDLE), "u")
  );
});
