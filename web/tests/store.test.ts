import assert from "node:assert/strict";
import { execFileSync } from "node:child_process";
import { readdirSync, readFileSync } from "node:fs";
import path from "node:path";
import { test } from "node:test";

import robots from "../app/robots.ts";
import { PRODUCT_SLUGS, PRODUCTS_BY_SLUG, STUDIO } from "../lib/catalog.ts";
import {
  BUYER_COOKIE,
  buyerIp,
  completedOrder,
  createCheckout,
  returnPath,
  storeUnavailable,
} from "../lib/checkout.ts";
import type { FetchLike } from "../lib/checkout.ts";
import { FAQ_CREDIT_PATH, FAQ_PATH } from "../lib/faq.ts";
import {
  BUNDLE,
  bundleSummary,
  bundleValue,
  checkoutHref,
  CREDIT_DAYS,
  EDITION,
  EDITION_SLUGS,
  formatPrice,
  inEdition,
  isStoreDownload,
  nameOf,
  PAID_SLUGS,
  parseSelection,
  polarApi,
  polarProductIds,
  PORTAL,
  priceOf,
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

void test("every paid plugin has one price, the one the hero, pricing section and FAQ quote for all", () => {
  // They print priceOf(PAID_SLUGS[0]) as what each paid plugin costs. To price plugins apart, word
  // that copy per product first.
  const prices = new Set(PAID_SLUGS.map((slug) => priceOf(slug)));
  assert.deepEqual(
    [...prices],
    [priceOf(PAID_SLUGS[0])],
    `paid prices differ: ${PAID_SLUGS.map((slug) => `${slug} ${priceOf(slug)}`).join(", ")}`
  );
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

void test("buyers get their invoices from the portal, linked through PORTAL, never a second copy of its URL", () => {
  const app = new URL("../app/", import.meta.url);
  for (const file of readdirSync(app, { encoding: "utf-8", recursive: true })) {
    if (file.endsWith(".tsx")) {
      assert.doesNotMatch(
        readFileSync(new URL(file, app), "utf-8"),
        /polar\.sh\/[^"'`\s]*portal/u,
        `app/${file} spells out the customer portal's URL: link PORTAL from lib/store.ts`
      );
    }
  }
  // Polar's portal lets a buyer download an invoice and add a company name, tax ID or billing
  // address to it, so the answers send buyers there rather than asking them to write.
  const answers: [string, RegExp][] = [
    [
      "support/page.tsx",
      /<summary>An invoice[^<]*<\/summary>(?<body>.*?)<\/details>/su,
    ],
    ["faq/page.tsx", /id="payment"(?<body>.*?)<\/Question>/su],
  ];
  for (const [file, pattern] of answers) {
    const body = pattern.exec(readFileSync(new URL(file, app), "utf-8"))?.groups
      ?.body;
    assert.ok(body !== undefined, `app/${file} has no invoice answer`);
    assert.match(
      body,
      /href=\{PORTAL\}/u,
      `app/${file}'s invoice answer links PORTAL`
    );
    assert.match(
      body,
      /tax\s+ID/u,
      `app/${file}'s invoice answer says a tax ID can be added`
    );
  }
});

void test("a buyer who lost the email they bought with proves the order before it moves", () => {
  const support = readFileSync(
    new URL("../app/support/page.tsx", import.meta.url),
    "utf-8"
  );
  const body =
    /<summary>I can’t reach the email I bought with<\/summary>(?<body>.*?)<\/details>/su.exec(
      support
    )?.groups?.body;
  assert.ok(
    body !== undefined,
    "app/support/page.tsx lost its lost-email answer"
  );
  assert.match(
    body,
    /receipt\s+or\s+invoice/u,
    "ask for the Polar receipt or invoice, which ties the buyer to the order, before moving it"
  );
  assert.match(
    body,
    /last four digits of the card[^.]*billing name and country/su,
    "without a receipt, the buyer proves the order with the card's last four digits, the billing name and country (factory/release/README.md, A lost purchase email)"
  );
  assert.match(
    body,
    /Never send a full card number/u,
    "the lost-email answer must tell buyers never to send a full card number"
  );
});

void test("a buyer who can still sign in changes their own email in the portal", () => {
  const support = readFileSync(
    new URL("../app/support/page.tsx", import.meta.url),
    "utf-8"
  );
  const body =
    /<summary>I can’t reach the email I bought with<\/summary>(?<body>.*?)<\/details>/su.exec(
      support
    )?.groups?.body;
  assert.ok(
    body !== undefined,
    "app/support/page.tsx lost its lost-email answer"
  );
  // The store allows email address changes in Polar's customer portal. Signing in takes a code sent
  // to the old address, so the proof route stays for buyers who can no longer read it.
  assert.match(
    body,
    /href=\{PORTAL\}[^]*?change\s+your\s+email\s+address\s+yourself\s+in\s+the\s+portal/u,
    "the lost-email answer must first say that a buyer whose old address still receives mail can sign in to their downloads (linked through PORTAL) and change their email address there"
  );
  assert.match(
    body,
    /Can’t sign in\?/u,
    "the proof-of-purchase route must stay for buyers who cannot sign in"
  );
});

void test("the home page's bundle section states the credit for single plug-ins and links the FAQ's answer", () => {
  assert.equal(FAQ_CREDIT_PATH, `${FAQ_PATH}#credit`);
  assert.match(
    readFileSync(new URL("../app/faq/page.tsx", import.meta.url), "utf-8"),
    /id="credit"/u,
    "app/faq/page.tsx's credit answer must keep the id FAQ_CREDIT_PATH links"
  );
  const home = readFileSync(
    new URL("../app/page.tsx", import.meta.url),
    "utf-8"
  );
  const section =
    /id="buy"(?<body>.*?)<\/section>/su.exec(home)?.groups?.body ?? "";
  assert.match(
    section,
    /counts\s+in\s+full\s+towards\s+\{nameOf\(BUNDLE\)\},\s+up\s+to\s+its\s+price:\s+ask\s+us\s+and\s+we\s+send\s+you\s+a\s+code\s+that\s+works\s+once\./u,
    "app/page.tsx's bundle section must say what single plug-ins cost counts in full towards the bundle, on request, by a one-use code, as the FAQ's credit answer does"
  );
  assert.match(
    section,
    /href=\{FAQ_CREDIT_PATH\}/u,
    "app/page.tsx's credit sentence must link the FAQ's answer through FAQ_CREDIT_PATH"
  );
});

const readApp = (file: string): string =>
  readFileSync(new URL(`../app/${file}`, import.meta.url), "utf-8");

void test("where the bundle is offered it shows its value, and a paid plug-in's Buy says its price counts towards the bundle", () => {
  for (const file of ["hero.tsx", "page.tsx", "plugins/product-offer.tsx"]) {
    assert.match(
      readApp(file),
      /\{bundleValue\(\)\}/u,
      `app/${file} offers ${nameOf(BUNDLE)}: show its value there with bundleValue()`
    );
  }
  assert.match(
    readApp("plugins/product-offer.tsx").replaceAll(/\s+/gu, " "),
    /counts towards \{nameOf\(BUNDLE\)\} later\.\{" "\} <Link href=\{FAQ_CREDIT_PATH\}>/u,
    "app/plugins/product-offer.tsx must say beside the Buy buttons that a single's price counts towards the bundle later, linking the FAQ's credit answer"
  );
});

void test("the credit towards the bundle works for as long as store.py credit's code does", () => {
  const script =
    "import sys; sys.path.insert(0, sys.argv[1]); import store; print(store.CREDIT_DAYS)";
  const days = Number(
    execFileSync(
      "python3",
      [
        "-I",
        "-c",
        script,
        new URL("../../factory/release", import.meta.url).pathname,
      ],
      { encoding: "utf-8" }
    ).trim()
  );
  assert.equal(
    days,
    CREDIT_DAYS,
    "lib/store.ts CREDIT_DAYS, which the support page and the FAQ quote, must equal factory/release/store.py CREDIT_DAYS, the end date the credit code gets"
  );
  for (const file of ["support/page.tsx", "faq/page.tsx"]) {
    assert.match(
      readFileSync(new URL(`../app/${file}`, import.meta.url), "utf-8"),
      /\{CREDIT_DAYS\} days/u,
      `app/${file}'s credit answer says how long the code works, from CREDIT_DAYS`
    );
  }
});

void test("the bundle sells as the edition on sale, keyed by its year", () => {
  assert.equal(storeKey(BUNDLE), `edition-${EDITION}`);
  assert.equal(nameOf(BUNDLE), `${STUDIO.store.bundle.name} ${EDITION}`);
  for (const slug of PAID_SLUGS) {
    assert.equal(storeKey(slug), slug);
  }
});

void test("the bundle summary lists every edition plug-in from studio.json and computes the saving", () => {
  const summary = bundleSummary();
  const expectedSlugs = PRODUCT_SLUGS.filter((slug) => {
    const meta = STUDIO.products[slug];
    return (
      meta.tier === "paid" &&
      "firstEdition" in meta &&
      meta.firstEdition <= EDITION
    );
  });
  const expectedSeparate = expectedSlugs.reduce(
    (sum, slug) => sum + priceOf(slug),
    0
  );
  assert.deepEqual(summary.slugs, expectedSlugs);
  assert.equal(summary.count, expectedSlugs.length);
  assert.equal(summary.price, STUDIO.store.bundle.price);
  assert.equal(summary.separateTotal, expectedSeparate);
  assert.equal(summary.savings, expectedSeparate - STUDIO.store.bundle.price);
  assert.ok(summary.savings > 0);
  assert.equal(summary.perPlugin, summary.price / summary.count);
  const cents = (summary.price / summary.count).toFixed(2);
  assert.equal(
    bundleValue(),
    `${summary.count} paid plugins for $${summary.price}, about $${cents} each, against $${expectedSeparate} bought one by one`
  );
  // The home page's bundle section derives its plug-in list and saving directly from bundleSummary().
  const homePage = readFileSync(
    new URL("../app/page.tsx", import.meta.url),
    "utf-8"
  );
  assert.match(homePage, /bundleSummary\(/u);
  assert.match(homePage, /bundle__list/u);
  assert.match(
    homePage,
    /separately/u,
    "home page bundle section must show separate vs bundle total"
  );
  assert.equal(formatPrice(summary.price), `$${STUDIO.store.bundle.price}`);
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

void test("a paid product with no published release yet shows no Buy link, while a GitHub outage keeps Buy live", () => {
  const [firstPaid] = PAID_SLUGS;
  assert.ok(firstPaid !== undefined);
  const product = PRODUCTS_BY_SLUG[firstPaid];
  const env = {
    POLAR_ACCESS_TOKEN: "t",
    POLAR_PRODUCT_IDS: JSON.stringify({
      [product.slug]: "p1",
      [storeKey(BUNDLE)]: "b1",
    }),
  };

  // GitHub answered cleanly and found no release for this product: suppress plain Buy links.
  const unreleased = productOffer(product, env, {
    hasRelease: false,
    unavailable: false,
  });
  assert.equal(unreleased.buy, null);
  assert.equal(unreleased.bundle, null);

  // Once a public release exists, both single and bundle Buy links are active.
  const released = productOffer(product, env, {
    hasRelease: true,
    unavailable: false,
  });
  assert.equal(released.buy, checkoutHref(product.slug));
  assert.equal(released.bundle, checkoutHref(BUNDLE));

  // If GitHub is temporarily unreachable, keep Buy active so an API outage doesn't break the store.
  const outage = productOffer(product, env, {
    hasRelease: false,
    unavailable: true,
  });
  assert.equal(outage.buy, checkoutHref(product.slug));
  assert.equal(outage.bundle, checkoutHref(BUNDLE));

  // Both plug-in page offer surfaces pass release presence and feed availability into productOffer.
  for (const file of ["plugins/product-offer.tsx", "plugins/[slug]/page.tsx"]) {
    const source = readFileSync(
      new URL(`../app/${file}`, import.meta.url),
      "utf-8"
    );
    assert.match(source, /productOffer\([^)]*hasRelease:/su, file);
    assert.match(source, /productOffer\([^)]*unavailable/su, file);
  }
});

void test("only a plug-in in the edition on sale offers the bundle", () => {
  const outside = PRODUCT_SLUGS.find((slug) => !EDITION_SLUGS.includes(slug));
  assert.ok(outside !== undefined);
  assert.equal(inEdition(outside), false);
  for (const slug of EDITION_SLUGS) {
    assert.equal(inEdition(slug), true);
  }
  const env = {
    POLAR_ACCESS_TOKEN: "t",
    POLAR_PRODUCT_IDS: JSON.stringify({
      [outside]: "p1",
      [storeKey(BUNDLE)]: "b1",
    }),
  };
  const offer = productOffer({ slug: outside, tier: "paid" }, env);
  assert.equal(offer.buy, checkoutHref(outside));
  assert.equal(offer.bundle, null);

  // Every other mention of the bundle on a plug-in's page is gated where it is written.
  const pages = new URL("../app/plugins/", import.meta.url);
  for (const file of readdirSync(pages, { encoding: "utf-8", recursive: true })
    .filter((name) => name.endsWith(".tsx"))
    .map((name) => name.split(path.sep).join("/"))) {
    const source = readFileSync(new URL(file, pages), "utf-8");
    for (const { index } of source.matchAll(/sellsHere\(BUNDLE\)/gu)) {
      assert.match(
        source.slice(Math.max(0, index - 200), index),
        /inEdition\(/u,
        `app/plugins/${file} offers the bundle where sellsHere(BUNDLE) holds: gate it on inEdition(slug) too, so a plug-in outside the edition on sale never offers it`
      );
    }
  }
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
  // The hero and catalogue bundle CTAs, and a plug-in page's offer and buy bar.
  assert.deepEqual([...new Set(buys.map(({ file }) => file))].toSorted(), [
    "hero.tsx",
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
  assert.equal(firstSeen.body.return_url, "https://example.test/#buy");
  // No address known: Polar isn't sent one, rather than a wrong one.
  assert.ok(!("customer_ip_address" in firstSeen.body));
  for (const key of ["discount_id", "discount_code"]) {
    assert.ok(
      !(key in firstSeen.body),
      `a checkout sends ${key}: the terms promise no seasonal sales (PRICE_PROMISE), so ask the owner and change the terms before the site applies a discount`
    );
  }
});

void test("a checkout passes Polar the buyer's address and the page to go back to", async () => {
  const [slug] = PAID_SLUGS;
  assert.ok(slug !== undefined);
  const bodies: unknown[] = [];
  await createCheckout(
    {
      ip: "203.0.113.7",
      item: slug,
      origin: "https://example.test",
      productId: "prod-1",
    },
    { POLAR_ACCESS_TOKEN: "t" },
    async (_url, init) => {
      bodies.push(
        typeof init?.body === "string"
          ? (JSON.parse(init.body) as unknown)
          : null
      );
      return await Promise.resolve(
        Response.json(
          { id: "c1", url: "https://sandbox.polar.sh/checkout/c1" },
          { status: 201 }
        )
      );
    }
  );
  const [body] = bodies;
  assert.ok(isRecord(body));
  assert.equal(body.customer_ip_address, "203.0.113.7");
  assert.equal(body.return_url, `https://example.test/plugins/${slug}`);
  assert.equal(returnPath(BUNDLE), "/#buy");
  assert.equal(returnPath(storeKey(BUNDLE)), "/#buy");
  assert.ok(
    readdirSync("app/plugins").includes("[slug]"),
    "plug-in pages live at /plugins/<slug>"
  );
  for (const paidSlug of PAID_SLUGS) {
    assert.equal(returnPath(paidSlug), `/plugins/${paidSlug}`);
  }
});

const ipFromHeaders = (headers: Record<string, string>): string | null =>
  buyerIp(new Headers(headers));

void test("the buyer's address is the first one Vercel forwards, and only ever an address", () => {
  assert.equal(
    ipFromHeaders({ "x-forwarded-for": "203.0.113.7, 10.0.0.1" }),
    "203.0.113.7"
  );
  assert.equal(
    ipFromHeaders({ "x-forwarded-for": " 2001:db8::1 " }),
    "2001:db8::1"
  );
  assert.equal(ipFromHeaders({ "x-real-ip": "198.51.100.2" }), "198.51.100.2");
  assert.equal(ipFromHeaders({ "x-forwarded-for": "unknown" }), null);
  assert.equal(ipFromHeaders({ "x-forwarded-for": "<script>" }), null);
  assert.equal(ipFromHeaders({}), null);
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
  const response = await GET(
    new Request(`${preview}${checkoutHref(slug)}`, {
      headers: { "x-forwarded-for": "203.0.113.7, 76.76.21.21" },
    })
  );
  assert.equal(response.status, 303);
  assert.equal(
    response.headers.get("Location"),
    "https://sandbox.polar.sh/checkout/c1"
  );
  assert.ok(isRecord(body) && typeof body.success_url === "string");
  assert.equal(body.success_url, `${preview}/thanks?checkout_id={CHECKOUT_ID}`);
  assert.equal(body.return_url, `${preview}/plugins/${slug}`);
  assert.equal(body.customer_ip_address, "203.0.113.7");
  const cookie = response.headers.get("Set-Cookie");
  assert.ok(cookie !== null);
  const nonce = new RegExp(
    `^${BUYER_COOKIE}=(?<nonce>[0-9a-f-]{36});`,
    "u"
  ).exec(cookie)?.groups?.nonce;
  assert.ok(nonce !== undefined, cookie);
  assert.ok(isRecord(body.metadata));
  assert.equal(body.metadata.buyer, nonce);
  for (const part of ["Path=/thanks", "HttpOnly", "SameSite=Lax", "Secure"]) {
    assert.ok(cookie.includes(`; ${part}`), part);
  }
  assert.notEqual(
    new URL(body.success_url).origin,
    new URL(STUDIO.website).origin
  );
});

const CHECKOUT = "0b1e2c3d-4e5f-4a6b-8c7d-9e0f1a2b3c4d";
const NONCE = "7c9e6679-7425-40de-944b-e07fc1f90ae7";
const NOW = Date.parse("2026-12-05T12:00:00Z");

// The checkout made its customer: the customer's only order is this checkout's, and newer.
const firstOrder = {
  items: [
    { checkout_id: CHECKOUT, customer: { created_at: "2026-12-05T11:05:00Z" } },
  ],
  pagination: { max_page: 1, total_count: 1 },
};
const PORTAL_LINK =
  "https://polar.sh/human-being-audio/portal?customer_session_token=polar_mst_x";

interface MockPolarCall {
  url: string;
  method: string | undefined;
  body: unknown;
  auth: string | null;
}

interface PolarMockOptions {
  orders?: { status: number; body: unknown };
  session?: { status: number; body: unknown };
}

// A Polar that answers the thanks page's calls: the checkout, the customer's orders, then a
// customer session.
const polarFor = (
  checkout: Record<string, unknown> | null,
  {
    orders = { body: firstOrder, status: 200 },
    session = { body: { customer_portal_url: PORTAL_LINK }, status: 201 },
  }: PolarMockOptions = {}
): { calls: MockPolarCall[]; send: FetchLike } => {
  const calls: MockPolarCall[] = [];
  const send: FetchLike = async (input, init) => {
    const url = String(input);
    const headers = new Headers(init?.headers);
    calls.push({
      auth: headers.get("Authorization"),
      body:
        typeof init?.body === "string"
          ? (JSON.parse(init.body) as unknown)
          : undefined,
      method: init?.method,
      url,
    });
    if (url.endsWith("/customer-sessions/")) {
      return await Promise.resolve(
        Response.json(session.body, { status: session.status })
      );
    }
    if (url.includes("/orders/")) {
      return await Promise.resolve(
        Response.json(orders.body, { status: orders.status })
      );
    }
    return await Promise.resolve(
      checkout === null
        ? new Response("Not found", { status: 404 })
        : Response.json(checkout)
    );
  };
  return { calls, send };
};

const [firstPaidSlug] = PAID_SLUGS;
if (firstPaidSlug === undefined) {
  throw new Error("Expected at least one paid product");
}

const paid: Record<string, unknown> = {
  created_at: "2026-12-05T11:00:00Z",
  customer_id: "cust-1",
  expires_at: "2026-12-06T10:00:00Z",
  id: CHECKOUT,
  metadata: { buyer: NONCE, item: firstPaidSlug },
  product: { name: "Polar's own name" },
  status: "succeeded",
};

const makeOrder = (customerCreatedAt: string, checkoutId = CHECKOUT) => ({
  checkout_id: checkoutId,
  customer: { created_at: customerCreatedAt },
});

const timedOutFetch: FetchLike = async () =>
  await Promise.reject(new Error("timed out"));

void test("after paying, the thanks page names the purchase and opens the downloads signed in", async (t) => {
  t.mock.method(console, "error", noop);
  const env = { POLAR_ACCESS_TOKEN: "polar_oat_test" };
  const { calls, send } = polarFor(paid);
  const order = await completedOrder(CHECKOUT, NONCE, env, send, NOW);
  assert.deepEqual(order, {
    portal: PORTAL_LINK,
    product: nameOf(firstPaidSlug),
  });
  assert.deepEqual(
    calls.map(({ url, method }) => [method, url]),
    [
      ["GET", `https://sandbox-api.polar.sh/v1/checkouts/${CHECKOUT}`],
      [
        "GET",
        "https://sandbox-api.polar.sh/v1/orders/?customer_id=cust-1&limit=2",
      ],
      ["POST", "https://sandbox-api.polar.sh/v1/customer-sessions/"],
    ]
  );
  assert.deepEqual(calls[2]?.body, { customer_id: "cust-1" });
  assert.ok(calls.every(({ auth }) => auth === "Bearer polar_oat_test"));

  const bundle = await completedOrder(
    CHECKOUT,
    NONCE,
    env,
    polarFor({ ...paid, metadata: { buyer: NONCE, item: "edition-2027" } })
      .send,
    NOW
  );
  assert.equal(bundle.product, `${STUDIO.store.bundle.name} 2027`);
  const unknown = await completedOrder(
    CHECKOUT,
    NONCE,
    env,
    polarFor({ ...paid, metadata: { buyer: NONCE } }).send,
    NOW
  );
  assert.equal(unknown.product, "Polar's own name");
});

void test("the thanks page opens downloads only for a paid checkout still inside its lifetime", async (t) => {
  t.mock.method(console, "error", noop);
  const env = { POLAR_ACCESS_TOKEN: "t" };
  const none = { portal: null, product: null };
  await Promise.all(
    ["open", "confirmed", "expired", "failed"].map(async (status) => {
      assert.deepEqual(
        await completedOrder(
          CHECKOUT,
          NONCE,
          env,
          polarFor({ ...paid, status }).send,
          NOW
        ),
        none,
        status
      );
    })
  );
  const late = polarFor({ ...paid, expires_at: "2026-12-05T11:59:59Z" });
  assert.deepEqual(await completedOrder(CHECKOUT, NONCE, env, late.send, NOW), {
    portal: null,
    product: nameOf(firstPaidSlug),
  });
  assert.equal(
    late.calls.length,
    1,
    "no customer session once the checkout has expired"
  );
  // An id that isn't a checkout's, or a deployment without a store, never reaches Polar.
  const invalidCases: readonly (readonly [unknown, Record<string, string>])[] =
    [
      ["c1", env],
      [undefined, env],
      [["a", "b"], env],
      [CHECKOUT, {}],
    ];
  await Promise.all(
    invalidCases.map(async ([id, envHere]) => {
      const polar = polarFor(paid);
      assert.deepEqual(
        await completedOrder(id, NONCE, envHere, polar.send, NOW),
        none
      );
      assert.equal(polar.calls.length, 0);
    })
  );
});

void test("only the browser that started the checkout gets its downloads opened", async () => {
  const env = { POLAR_ACCESS_TOKEN: "t" };
  const none = { portal: null, product: null };
  // No cookie, or a malformed one: Polar is never asked.
  await Promise.all(
    [undefined, "", "x; Path=/"].map(async (nonce) => {
      const polar = polarFor(paid);
      assert.deepEqual(
        await completedOrder(CHECKOUT, nonce, env, polar.send, NOW),
        none
      );
      assert.equal(polar.calls.length, 0);
    })
  );
  // Someone else's checkout id, with their own cookie: no name, no session.
  const other = polarFor(paid);
  assert.deepEqual(
    await completedOrder(
      CHECKOUT,
      "11111111-2222-4333-8444-555555555555",
      env,
      other.send,
      NOW
    ),
    none
  );
  assert.equal(other.calls.length, 1);
  // A checkout made without a nonce opens nothing either.
  const bare = polarFor({ ...paid, metadata: { item: firstPaidSlug } });
  assert.deepEqual(
    await completedOrder(CHECKOUT, NONCE, env, bare.send, NOW),
    none
  );
});

void test("paying with someone else's email never opens their portal", async (t) => {
  t.mock.method(console, "error", noop);
  const env = { POLAR_ACCESS_TOKEN: "t" };
  const named = { portal: null, product: nameOf(firstPaidSlug) };
  const cases: Record<string, unknown> = {
    // Polar filed the checkout under a customer who existed before it.
    "an existing customer": {
      items: [makeOrder("2026-01-01T00:00:00Z")],
      pagination: { total_count: 1 },
    },
    // The customer has bought before: their other orders aren't this buyer's to open.
    "a customer with other orders": {
      items: [
        makeOrder("2026-12-05T11:05:00Z"),
        makeOrder("2026-12-05T11:05:00Z", "other"),
      ],
      pagination: { total_count: 2 },
    },
    "a customer whose order is another checkout's": {
      items: [makeOrder("2026-12-05T11:05:00Z", "other")],
      pagination: { total_count: 1 },
    },
    "an order Polar hasn't listed yet": {
      items: [],
      pagination: { total_count: 0 },
    },
  };
  await Promise.all(
    Object.entries(cases).map(async ([name, body]) => {
      const polar = polarFor(paid, { orders: { body, status: 200 } });
      assert.deepEqual(
        await completedOrder(CHECKOUT, NONCE, env, polar.send, NOW),
        named,
        name
      );
      assert.ok(
        !polar.calls.some(({ url }) => url.endsWith("/customer-sessions/")),
        `${name} gets no session`
      );
    })
  );
  // A token without orders:read can't tell, so it signs nobody in.
  const scope = polarFor(paid, {
    orders: { body: { detail: "insufficient_scope" }, status: 403 },
  });
  assert.deepEqual(
    await completedOrder(CHECKOUT, NONCE, env, scope.send, NOW),
    named
  );
  assert.ok(
    !scope.calls.some(({ url }) => url.endsWith("/customer-sessions/"))
  );
});

void test("when Polar can't help, the thanks page falls back to the portal's sign-in", async (t) => {
  const errors = t.mock.method(console, "error", noop);
  const env = { POLAR_ACCESS_TOKEN: "t" };
  assert.deepEqual(
    await completedOrder(CHECKOUT, NONCE, env, polarFor(null).send, NOW),
    { portal: null, product: null }
  );
  // A token without customer_sessions:write still names the purchase.
  const scope = polarFor(paid, {
    session: { body: { detail: "insufficient_scope" }, status: 403 },
  });
  assert.deepEqual(
    await completedOrder(CHECKOUT, NONCE, env, scope.send, NOW),
    { portal: null, product: nameOf(firstPaidSlug) }
  );
  const insecure = polarFor(paid, {
    session: {
      body: { customer_portal_url: "http://polar.sh/x" },
      status: 201,
    },
  });
  const insecureOrder = await completedOrder(
    CHECKOUT,
    NONCE,
    env,
    insecure.send,
    NOW
  );
  assert.equal(insecureOrder.portal, null);
  assert.deepEqual(
    await completedOrder(CHECKOUT, NONCE, env, timedOutFetch, NOW),
    {
      portal: null,
      product: null,
    }
  );
  // The signed-in link is never logged.
  assert.ok(
    errors.mock.calls.every(
      ({ arguments: args }) =>
        !String(args[0]).includes("customer_session_token")
    )
  );
});

void test("the thanks page keeps the portal's sign-in as its fallback and counts the checkout", () => {
  const page = readFileSync("app/thanks/page.tsx", "utf-8");
  assert.match(page, /href=\{order\.portal \?\? PORTAL\}/u);
  assert.match(
    page,
    /<TrackOnce name="checkout_completed" param="checkout_id" \/>/u
  );
  assert.match(page, /referrer: "no-referrer"/u);
  assert.match(
    page,
    /completedOrder\(\s*checkoutId,\s*cookieStore\.get\(BUYER_COOKIE\)\?\.value/u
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
