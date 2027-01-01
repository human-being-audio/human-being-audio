import assert from "node:assert/strict";
import { execFileSync } from "node:child_process";
import { once } from "node:events";
import { readdirSync, readFileSync } from "node:fs";
import path from "node:path";
import { test } from "node:test";

import { Effect, Fiber, Layer, Stream } from "effect";
import { FetchHttpClient } from "effect/http";
import { TestClock } from "effect/testing";

import robots from "../app/robots.ts";
import {
  PRODUCT_SLUGS,
  PRODUCTS_BY_SLUG,
  RELEASED_SLUGS,
  STUDIO,
} from "../lib/catalog.ts";
import {
  BUYER_COOKIE,
  buyerIp,
  checkoutCreate,
  returnPath,
  storeUnavailable,
} from "../lib/checkout.ts";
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
  isOffered,
  isStoreDownload,
  nameOf,
  PAID_SLUGS,
  PLUGIN_PRICE,
  parseSelection,
  PORTAL,
  priceOf,
  productOffer,
  sellsHere,
  storeKey,
  SUPPORT_EMAIL,
} from "../lib/store.ts";
import type { Sales } from "../lib/store.ts";
import { pluginPath } from "../lib/structured-data.ts";
import { analyticsWith } from "../server/analytics.ts";
import { completedOrder, startCheckout } from "../server/checkout.ts";
import { Polar, PolarLive } from "../server/polar.ts";
import { readSales } from "../server/sales.ts";
import type { FetchCall, Logged } from "./effect.ts";
import {
  after,
  capturedLogs,
  environment,
  fakeFetch,
  runWith,
} from "./effect.ts";
import { PAID_ONLY } from "./listing.ts";

const isRecord = (value: unknown): value is Record<string, unknown> =>
  typeof value === "object" && value !== null;

const readSelectionHref = (href: string) =>
  parseSelection(new URL(href, STUDIO.website).searchParams);

const free = RELEASED_SLUGS.filter(
  (slug) => STUDIO.products[slug].tier === "free"
);
// Every paid plug-in studio.json prices, listed or not.
const PRICED = RELEASED_SLUGS.filter(
  (slug) => STUDIO.products[slug].tier === "paid"
);

void test("studio.json splits the catalogue into a free tier and priced paid products", () => {
  assert.ok(free.length > 0 && PRICED.length > 0);
  assert.equal(free.length + PRICED.length, RELEASED_SLUGS.length);
  assert.deepEqual(
    PAID_SLUGS,
    PRICED.filter((slug) => PRODUCT_SLUGS.includes(slug)),
    "the site sells exactly the paid plug-ins it lists"
  );
  for (const slug of PRICED) {
    const product = PRODUCTS_BY_SLUG[slug];
    assert.equal(product.tier, "paid", slug);
    if (product.tier === "paid") {
      assert.ok(product.price > 0, slug);
    }
  }
  assert.ok(STUDIO.store.bundle.price > 0);
});

void test("every paid plugin has one price, the one the hero, pricing section and FAQ quote for all", () => {
  // They print PLUGIN_PRICE as what each paid plugin costs. To price plugins apart, word that copy
  // per product first.
  const prices = new Set(PRICED.map((slug) => priceOf(slug)));
  assert.deepEqual(
    [...prices],
    [PLUGIN_PRICE],
    `paid prices differ: ${PRICED.map((slug) => `${slug} ${priceOf(slug)}`).join(", ")}`
  );
});

void test("every paid plugin names the first All Plugins edition that includes it", () => {
  assert.ok(Number.isInteger(EDITION) && EDITION >= 2027);
  for (const slug of PRICED) {
    const product = PRODUCTS_BY_SLUG[slug];
    assert.equal(product.tier, "paid", slug);
    if (product.tier === "paid") {
      assert.ok(Number.isInteger(product.firstEdition), slug);
    }
  }
  for (const slug of free) {
    assert.equal(PRODUCTS_BY_SLUG[slug].tier, "free", slug);
  }
  // The edition on sale holds the paid plug-ins the site lists, none while it lists none.
  for (const slug of PRICED) {
    const product = PRODUCTS_BY_SLUG[slug];
    if (product.tier === "paid") {
      assert.equal(
        EDITION_SLUGS.includes(slug),
        PAID_SLUGS.includes(slug) && product.firstEdition <= EDITION,
        slug
      );
    }
  }
  assert.ok(
    PRICED.some((slug) => {
      const product = PRODUCTS_BY_SLUG[slug];
      return product.tier === "paid" && product.firstEdition <= EDITION;
    }),
    `no paid plug-in is in the ${EDITION} edition`
  );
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

void test(
  "the bundle summary lists every edition plug-in from studio.json and computes the saving",
  PAID_ONLY,
  () => {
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
  }
);

void test("every installer of a paid product, and only of a paid product, comes from the store", () => {
  for (const slug of PRODUCT_SLUGS) {
    const paid = STUDIO.products[slug].tier === "paid";
    for (const os of ["macos", "windows", "linux"] as const) {
      assert.equal(isStoreDownload(slug, os), paid, `${slug} ${os}`);
    }
  }
});

void test(
  "a Buy link names one paid product or the bundle, and nothing else is sold",
  PAID_ONLY,
  () => {
    for (const key of [...PAID_SLUGS, BUNDLE]) {
      assert.equal(readSelectionHref(checkoutHref(key)), key);
    }
    const [firstFree] = free;
    assert.ok(firstFree !== undefined);
    assert.equal(readSelectionHref(`/api/checkout?item=${firstFree}`), null);
    assert.equal(readSelectionHref("/api/checkout?item=nope"), null);
    assert.equal(readSelectionHref("/api/checkout"), null);
  }
);

const NOTHING_SOLD: Sales = { productIds: {}, token: false };

void test(
  "a deployment sells only what its store has a product and a token for",
  PAID_ONLY,
  () => {
    const [paid, secondPaid] = PAID_SLUGS;
    assert.ok(paid !== undefined && secondPaid !== undefined);
    const productIds = { [paid]: "p1", [storeKey(BUNDLE)]: "p2" };
    assert.equal(sellsHere(paid, NOTHING_SOLD), false);
    assert.equal(sellsHere(paid, { productIds, token: false }), false);
    assert.equal(sellsHere(paid, { productIds: {}, token: true }), false);
    assert.equal(sellsHere(paid, { productIds, token: true }), true);
    assert.equal(sellsHere(BUNDLE, { productIds, token: true }), true);
    assert.equal(sellsHere(secondPaid, { productIds, token: true }), false);
    assert.equal(
      sellsHere(paid, { productIds: { [paid]: "" }, token: true }),
      false,
      "an empty product id is no product"
    );
  }
);

void test(
  "a sold product's card offers Buy with or without a GitHub release",
  PAID_ONLY,
  () => {
    const [firstPaid] = PAID_SLUGS;
    const [firstFree] = free;
    assert.ok(firstPaid !== undefined && firstFree !== undefined);
    const product = PRODUCTS_BY_SLUG[firstPaid];
    const sales: Sales = { productIds: { [product.slug]: "p1" }, token: true };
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
    const sold = productOffer(product, sales);
    // The offer takes no release: Buy can't depend on GitHub's answer.
    assert.equal(sold.buy, checkoutHref(product.slug));
    assert.equal(sold.linked(installer), false);
    assert.equal(sold.linked(archive), false);
    assert.equal(sold.linked({ store: true }), false);
    const unsold = productOffer(product, NOTHING_SOLD);
    assert.equal(unsold.buy, null);
    assert.equal(unsold.linked(installer), true);
    assert.equal(unsold.linked(archive), true);
    assert.equal(unsold.linked({ store: true }), false);
    const freeProduct = PRODUCTS_BY_SLUG[firstFree];
    const freeSales: Sales = { productIds: { [firstFree]: "p2" }, token: true };
    assert.equal(productOffer(freeProduct, freeSales).buy, null);
    assert.equal(
      productOffer(freeProduct, freeSales).linked({
        url: "https://github.com/b.tar.gz",
      }),
      true
    );
  }
);

void test(
  "a paid product with no published release yet shows no Buy link, while a GitHub outage keeps Buy live",
  PAID_ONLY,
  () => {
    const [firstPaid] = PAID_SLUGS;
    assert.ok(firstPaid !== undefined);
    const product = PRODUCTS_BY_SLUG[firstPaid];
    const sales: Sales = {
      productIds: { [product.slug]: "p1", [storeKey(BUNDLE)]: "b1" },
      token: true,
    };

    // GitHub answered cleanly and found no release for this product: suppress plain Buy links.
    const unreleased = productOffer(product, sales, {
      hasRelease: false,
      unavailable: false,
    });
    assert.equal(unreleased.buy, null);
    assert.equal(unreleased.bundle, null);

    // Once a public release exists, both single and bundle Buy links are active.
    const released = productOffer(product, sales, {
      hasRelease: true,
      unavailable: false,
    });
    assert.equal(released.buy, checkoutHref(product.slug));
    assert.equal(released.bundle, checkoutHref(BUNDLE));

    // If GitHub is temporarily unreachable, keep Buy active so an API outage doesn't break the store.
    const outage = productOffer(product, sales, {
      hasRelease: false,
      unavailable: true,
    });
    assert.equal(outage.buy, checkoutHref(product.slug));
    assert.equal(outage.bundle, checkoutHref(BUNDLE));

    // Both plug-in page offer surfaces pass release presence and feed availability into productOffer.
    for (const file of [
      "plugins/product-offer.tsx",
      "plugins/[slug]/page.tsx",
    ]) {
      const source = readFileSync(
        new URL(`../app/${file}`, import.meta.url),
        "utf-8"
      );
      assert.match(source, /productOffer\([^)]*hasRelease:/su, file);
      assert.match(source, /productOffer\([^)]*unavailable/su, file);
    }
  }
);

void test(
  "only a plug-in in the edition on sale offers the bundle",
  PAID_ONLY,
  () => {
    const outside = PRODUCT_SLUGS.find((slug) => !EDITION_SLUGS.includes(slug));
    assert.ok(outside !== undefined);
    assert.equal(inEdition(outside), false);
    for (const slug of EDITION_SLUGS) {
      assert.equal(inEdition(slug), true);
    }
    const sales: Sales = {
      productIds: { [outside]: "p1", [storeKey(BUNDLE)]: "b1" },
      token: true,
    };
    const offer = productOffer({ slug: outside, tier: "paid" }, sales);
    // A plug-in sells alone only if the site offers it: every paid one is in the edition on sale.
    assert.equal(offer.buy, isOffered(outside) ? checkoutHref(outside) : null);
    assert.equal(offer.bundle, null);

    // Every other mention of the bundle on a plug-in's page is gated where it is written.
    const pages = new URL("../app/plugins/", import.meta.url);
    for (const file of readdirSync(pages, {
      encoding: "utf-8",
      recursive: true,
    })
      .filter((name) => name.endsWith(".tsx"))
      .map((name) => name.split(path.sep).join("/"))) {
      const source = readFileSync(new URL(file, pages), "utf-8");
      for (const { index } of source.matchAll(/sellsHere\(BUNDLE\b/gu)) {
        assert.match(
          source.slice(Math.max(0, index - 200), index),
          /inEdition\(/u,
          `app/plugins/${file} offers the bundle where sellsHere(BUNDLE) holds: gate it on inEdition(slug) too, so a plug-in outside the edition on sale never offers it`
        );
      }
    }
  }
);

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

const [firstPaidSlug] = PRICED;
if (firstPaidSlug === undefined) {
  throw new Error("Expected at least one paid product");
}

const STORE = {
  POLAR_ACCESS_TOKEN: "polar_oat_test",
  POLAR_PRODUCT_IDS: JSON.stringify({
    [firstPaidSlug]: "prod-1",
    [storeKey(BUNDLE)]: "prod-edition",
  }),
};

// The store's services on a Polar that answers `answer`: no request leaves the test, and every
// count and log line is kept.
const storeOn = (
  answer: Parameters<typeof fakeFetch>[0],
  variables: Record<string, string> = STORE
) => {
  const fetch = fakeFetch(answer);
  const logs = capturedLogs();
  const counted: [string, unknown][] = [];
  const layer = Layer.mergeAll(
    PolarLive,
    analyticsWith(async (event, properties) => {
      counted.push([event, properties]);
      await Promise.resolve();
    })
  ).pipe(
    Layer.provideMerge(
      Layer.mergeAll(
        FetchHttpClient.layer,
        fetch.layer,
        environment(variables),
        logs.layer
      )
    )
  );
  return { calls: fetch.calls, counted, layer, logs: logs.logs };
};

void test("what a page offers is what the environment sells, read once without asking Polar", async () => {
  const cases: [Record<string, string>, Sales][] = [
    [{}, NOTHING_SOLD],
    [
      STORE,
      {
        productIds: {
          [firstPaidSlug]: "prod-1",
          [storeKey(BUNDLE)]: "prod-edition",
        },
        token: true,
      },
    ],
    [
      { ...STORE, POLAR_PRODUCT_IDS: "{not json" },
      { productIds: {}, token: true },
    ],
  ];
  await Promise.all(
    cases.map(async ([variables, sales]) => {
      const store = storeOn(() => Response.error(), variables);
      assert.deepEqual(await runWith(store.layer, readSales), sales);
      assert.equal(store.calls.length, 0);
    })
  );
});

const created = (): Response =>
  Response.json(
    { id: "c1", url: "https://sandbox.polar.sh/checkout/c1" },
    { status: 201 }
  );

const sentBody = async (call: FetchCall | undefined): Promise<unknown> => {
  assert.ok(call !== undefined, "Polar was asked");
  return (await call.request.clone().json()) as unknown;
};

const buy = (href: string, headers: Record<string, string> = {}) =>
  startCheckout(new Request(href, { headers }));

void test(
  "a checkout is one product, versioned, and sends the buyer to Polar's hosted URL",
  PAID_ONLY,
  async () => {
    const store = storeOn(created);
    const response = await runWith(
      store.layer,
      buy(`https://example.test${checkoutHref(BUNDLE)}`)
    );
    assert.equal(response.status, 303);
    assert.equal(
      response.headers.get("Location"),
      "https://sandbox.polar.sh/checkout/c1"
    );
    assert.equal(response.headers.get("Cache-Control"), "no-store");
    assert.equal(store.calls.length, 1);
    const [call] = store.calls;
    assert.equal(call?.request.method, "POST");
    assert.equal(
      call?.request.url,
      "https://sandbox-api.polar.sh/v1/checkouts/"
    );
    const headers = call?.request.headers;
    assert.equal(headers?.get("Authorization"), "Bearer polar_oat_test");
    // Polar's API version comes from the catalogue, which factory/release/store.py reads too.
    assert.match(STUDIO.store.polarVersion, /^\d{4}-\d{2}$/u);
    assert.equal(headers?.get("Polar-Version"), STUDIO.store.polarVersion);
    const body = await sentBody(call);
    assert.ok(isRecord(body));
    assert.deepEqual(body.products, ["prod-edition"]);
    assert.equal(
      body.success_url,
      "https://example.test/thanks?checkout_id={CHECKOUT_ID}"
    );
    assert.ok(isRecord(body.metadata));
    assert.equal(body.metadata.item, storeKey(BUNDLE));
    assert.equal(body.return_url, "https://example.test/#buy");
    // No address known: Polar isn't sent one, rather than a wrong one.
    assert.ok(!("customer_ip_address" in body));
    for (const key of ["discount_id", "discount_code"]) {
      assert.ok(
        !(key in body),
        `a checkout sends ${key}: the terms promise no seasonal sales (PRICE_PROMISE), so ask the owner and change the terms before the site applies a discount`
      );
    }
    assert.deepEqual(store.counted, [
      ["checkout_started", { product: storeKey(BUNDLE) }],
    ]);
  }
);

void test("a checkout passes Polar the buyer's address and the page to go back to", () => {
  const body = checkoutCreate({
    ip: "203.0.113.7",
    item: firstPaidSlug,
    origin: "https://example.test",
    productId: "prod-1",
  });
  assert.equal(body.customer_ip_address, "203.0.113.7");
  assert.equal(
    body.return_url,
    `https://example.test${pluginPath(firstPaidSlug)}`
  );
  assert.deepEqual(body.metadata, { item: firstPaidSlug });
  assert.equal(returnPath(BUNDLE), "/#buy");
  assert.equal(returnPath(storeKey(BUNDLE)), "/#buy");
  assert.ok(
    readdirSync("app/plugins").includes("[slug]"),
    "plug-in pages live at /plugins/<slug>"
  );
  for (const paidSlug of PAID_SLUGS) {
    assert.equal(returnPath(paidSlug), pluginPath(paidSlug));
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

const unavailable = async (
  response: Response
): Promise<[number, string | null, string | null, string]> => [
  response.status,
  response.headers.get("Retry-After"),
  response.headers.get("Cache-Control"),
  await response.text(),
];

void test(
  "whatever keeps Polar from opening a checkout, the buyer gets the store's apology and no redirect",
  PAID_ONLY,
  async () => {
    const href = `https://example.test${checkoutHref(firstPaidSlug)}`;
    const expected = await unavailable(storeUnavailable(firstPaidSlug));
    const answers: Record<string, Parameters<typeof fakeFetch>[0]> = {
      "a body that isn't JSON": () => new Response("<html>", { status: 201 }),
      "a checkout without an https URL": () =>
        Response.json({ url: "http://insecure" }, { status: 201 }),
      "a refusal": () => new Response("no", { status: 422 }),
      "a Polar that stays down": () => new Response("busy", { status: 503 }),
      "no answer": async () =>
        await Promise.reject(new TypeError("fetch failed")),
    };
    for (const [name, answer] of Object.entries(answers)) {
      const store = storeOn(answer);
      // oxlint-disable-next-line no-await-in-loop -- one Polar at a time
      const response = await runWith(
        store.layer,
        buy(href).pipe(after("8 seconds"))
      );
      // oxlint-disable-next-line no-await-in-loop -- one Polar at a time
      assert.deepEqual(await unavailable(response), expected, name);
      assert.equal(response.headers.get("Location"), null, name);
      assert.equal(response.headers.get("Set-Cookie"), null, name);
      assert.deepEqual(store.counted, [], `${name} is not a checkout started`);
      assert.equal(store.logs.length, 1, name);
    }
    const unset: Record<string, string>[] = [
      { POLAR_ACCESS_TOKEN: "t" },
      { POLAR_PRODUCT_IDS: STORE.POLAR_PRODUCT_IDS },
    ];
    for (const variables of unset) {
      const store = storeOn(created, variables);
      // oxlint-disable-next-line no-await-in-loop -- one deployment at a time
      const response = await runWith(store.layer, buy(href));
      // oxlint-disable-next-line no-await-in-loop -- one deployment at a time
      assert.deepEqual(await unavailable(response), expected);
      assert.equal(
        store.calls.length,
        0,
        "a store that isn't set up asks Polar nothing"
      );
      assert.match(store.logs[0]?.text ?? "", /Store not configured for /u);
    }
  }
);

const garbled = (): Response => Response.json({ id: "c1" }, { status: 201 });

void test(
  "a checkout Polar answers in a shape it doesn't document is a typed error, and the buyer hears what a silent Polar says",
  PAID_ONLY,
  async () => {
    const error = await runWith(
      storeOn(garbled).layer,
      Effect.flip(
        Polar.pipe(
          Effect.flatMap((polar) =>
            polar.createCheckout(
              checkoutCreate({
                item: firstPaidSlug,
                origin: "https://example.test",
                productId: "prod-1",
              })
            )
          )
        )
      )
    );
    assert.equal(error._tag, "PolarUndecodable");
    const href = `https://example.test${checkoutHref(firstPaidSlug)}`;
    const store = storeOn(garbled);
    const answered = await runWith(store.layer, buy(href));
    assert.equal(store.calls.length, 1, "a body is never asked for again");
    const silent = storeOn(
      async () => await Promise.reject(new TypeError("fetch failed"))
    );
    const unanswered = await runWith(
      silent.layer,
      buy(href).pipe(after("8 seconds"))
    );
    assert.equal(silent.calls.length, 3, "the first ask and two more");
    assert.deepEqual(
      await unavailable(answered),
      await unavailable(unanswered)
    );
  }
);

void test(
  "a Polar that doesn't answer is given up after the 8 seconds a buyer has always waited",
  PAID_ONLY,
  async () => {
    // A Polar that never answers: the request ends only when the site gives up on it.
    const store = storeOn(async ({ signal }) => {
      await once(signal, "abort");
      throw new Error("aborted");
    });
    const { early, response } = await runWith(
      store.layer,
      Effect.gen(function* () {
        const fiber = yield* Effect.forkChild(
          buy(`https://example.test${checkoutHref(firstPaidSlug)}`)
        );
        yield* TestClock.adjust("7999 millis");
        const pending = fiber.pollUnsafe();
        yield* TestClock.adjust("1 millis");
        return { early: pending, response: yield* Fiber.join(fiber) };
      })
    );
    assert.equal(early, undefined, "still waiting on Polar at 7.999 s");
    assert.deepEqual(
      await unavailable(response),
      await unavailable(storeUnavailable(firstPaidSlug))
    );
    assert.equal(store.calls.length, 1);
  }
);

void test(
  "a Polar that asks the site to slow down is asked again after the wait it names",
  PAID_ONLY,
  async () => {
    const store = storeOn((_, call) =>
      call === 1
        ? new Response("slow down", {
            headers: { "Retry-After": "1" },
            status: 429,
          })
        : created()
    );
    const { asked, response } = await runWith(
      store.layer,
      Effect.gen(function* () {
        const fiber = yield* Effect.forkChild(
          buy(`https://example.test${checkoutHref(firstPaidSlug)}`)
        );
        yield* TestClock.adjust("999 millis");
        const before = store.calls.length;
        yield* TestClock.adjust("1 millis");
        return { asked: before, response: yield* Fiber.join(fiber) };
      })
    );
    assert.equal(asked, 1, "no second ask before the second Polar named");
    assert.equal(response.status, 303);
    assert.equal(store.calls.length, 2);
  }
);

void test(
  "a refused checkout keeps Polar's reason, cut short, in the log",
  PAID_ONLY,
  async () => {
    const detail = {
      detail: [
        {
          loc: ["body", "products", 0],
          msg: "Product does not exist.",
          type: "value_error",
        },
      ],
    };
    const refusal = async (answer: () => Response) =>
      await runWith(
        storeOn(answer).layer,
        Effect.flip(
          Polar.pipe(
            Effect.flatMap((polar) =>
              polar.createCheckout(
                checkoutCreate({
                  item: BUNDLE,
                  origin: "https://example.test",
                  productId: "p",
                })
              )
            )
          )
        )
      );
    const refused = await refusal(() => Response.json(detail, { status: 422 }));
    assert.ok(refused._tag === "PolarRefused");
    assert.equal(refused.status, 422);
    assert.ok(refused.detail.includes("Product does not exist."));
    const long = await refusal(
      () => new Response("x".repeat(5000), { status: 400 })
    );
    assert.ok(long._tag === "PolarRefused" && long.detail.length === 500);
    const store = storeOn(() => Response.json(detail, { status: 422 }));
    await runWith(
      store.layer,
      buy(`https://example.test${checkoutHref(firstPaidSlug)}`)
    );
    assert.match(store.logs[0]?.text ?? "", /Product does not exist\./u);
  }
);

void test(
  "a checkout returns the buyer to the deployment they bought from",
  PAID_ONLY,
  async () => {
    const preview = "https://studio-git-branch.vercel.app";
    const store = storeOn(created);
    const response = await runWith(
      store.layer,
      buy(`${preview}${checkoutHref(firstPaidSlug)}`, {
        "x-forwarded-for": "203.0.113.7, 76.76.21.21",
      })
    );
    assert.equal(response.status, 303);
    assert.equal(
      response.headers.get("Location"),
      "https://sandbox.polar.sh/checkout/c1"
    );
    const body = await sentBody(store.calls[0]);
    assert.ok(isRecord(body) && typeof body.success_url === "string");
    assert.equal(
      body.success_url,
      `${preview}/thanks?checkout_id={CHECKOUT_ID}`
    );
    assert.equal(body.return_url, `${preview}${pluginPath(firstPaidSlug)}`);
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
    const local = await runWith(
      storeOn(created).layer,
      buy(`http://localhost:3000${checkoutHref(firstPaidSlug)}`)
    );
    assert.ok(
      !(local.headers.get("Set-Cookie") ?? "").includes("Secure"),
      "a cookie over plain http is never marked Secure, or the browser drops it"
    );
  }
);

const CHECKOUT = "0b1e2c3d-4e5f-4a6b-8c7d-9e0f1a2b3c4d";
const NONCE = "7c9e6679-7425-40de-944b-e07fc1f90ae7";
const NOW = Date.parse("2026-12-05T12:00:00Z");

// An order as GET /v1/orders/ lists it, with the fields the site reads.
const polarOrder = (
  customerCreatedAt: string,
  checkoutId: string | null = CHECKOUT
) => ({
  checkout_id: checkoutId,
  currency: "usd",
  customer: { created_at: customerCreatedAt },
  metadata: {},
  net_amount: 4900,
  refunded_amount: 0,
  status: "paid",
});

const orderPage = (
  items: readonly unknown[],
  totalCount = items.length,
  maxPage = 1
) => ({ items, pagination: { max_page: maxPage, total_count: totalCount } });

// The checkout made its customer: the customer's only order is this checkout's, and newer.
const firstOrder = orderPage([polarOrder("2026-12-05T11:05:00Z")]);
const PORTAL_LINK =
  "https://polar.sh/human-being-audio/portal?customer_session_token=polar_mst_x";

interface PolarAnswers {
  orders?: { status: number; body: unknown };
  session?: { status: number; body: unknown };
}

// A Polar that answers the thanks page's calls: the checkout, the customer's orders, then a
// customer session.
const polarFor =
  (
    checkout: Record<string, unknown> | null,
    {
      orders = { body: firstOrder, status: 200 },
      session = { body: { customer_portal_url: PORTAL_LINK }, status: 201 },
    }: PolarAnswers = {}
  ) =>
  (request: Request): Response => {
    const { pathname } = new URL(request.url);
    if (pathname.endsWith("/customer-sessions/")) {
      return Response.json(session.body, { status: session.status });
    }
    if (pathname.endsWith("/orders/")) {
      return Response.json(orders.body, { status: orders.status });
    }
    return checkout === null
      ? new Response("Not found", { status: 404 })
      : Response.json(checkout);
  };

// The thanks page's question at NOW, asked of a Polar that answers `answer`.
const thank = async (
  answer: Parameters<typeof fakeFetch>[0],
  [checkoutId, nonce]: readonly [unknown, unknown] = [CHECKOUT, NONCE],
  variables: Record<string, string> = STORE
) => {
  const store = storeOn(answer, variables);
  const order = await runWith(
    store.layer,
    TestClock.setTime(NOW).pipe(
      Effect.andThen(completedOrder(checkoutId, nonce).pipe(after("5 seconds")))
    )
  );
  return { ...store, order };
};

void test("Polar's orders are read a page at a time until its last page", async () => {
  const store = storeOn((request) => {
    const page = Number(new URL(request.url).searchParams.get("page"));
    return Response.json(
      orderPage([polarOrder(`2026-12-0${page}T00:00:00Z`)], 3, 3)
    );
  });
  const orders = await runWith(
    store.layer,
    Polar.pipe(
      Effect.flatMap((polar) =>
        Stream.runCollect(
          polar.orders({ createdAfter: "2026-12-01T00:00:00Z" })
        )
      )
    )
  );
  assert.equal(orders.length, 3);
  assert.deepEqual(
    store.calls.map(({ request }) =>
      Object.fromEntries(new URL(request.url).searchParams)
    ),
    [1, 2, 3].map((page) => ({
      created_after: "2026-12-01T00:00:00Z",
      limit: "100",
      page: String(page),
    }))
  );
});

void test("without a token Polar's service still starts, and every call is refused here without asking Polar", async () => {
  const store = storeOn(created, {});
  const failures = await runWith(
    store.layer,
    Effect.gen(function* () {
      const polar = yield* Polar;
      return yield* Effect.all([
        Effect.flip(
          polar.createCheckout(
            checkoutCreate({
              item: firstPaidSlug,
              origin: "https://example.test",
              productId: "prod-1",
            })
          )
        ),
        Effect.flip(polar.checkout(CHECKOUT)),
        Effect.flip(polar.customerOrders("cust-1")),
        Effect.flip(polar.customerSession("cust-1")),
        Effect.flip(polar.products(["prod-1"])),
        Effect.flip(Stream.runCollect(polar.orders({}))),
      ]);
    })
  );
  assert.deepEqual(
    failures.map(({ _tag }) => _tag),
    Array.from({ length: 6 }, () => "PolarUnconfigured")
  );
  assert.equal(store.calls.length, 0);
});

const paid: Record<string, unknown> = {
  created_at: "2026-12-05T11:00:00Z",
  customer_id: "cust-1",
  expires_at: "2026-12-06T10:00:00Z",
  id: CHECKOUT,
  metadata: { buyer: NONCE, item: firstPaidSlug },
  product: { name: "Polar's own name" },
  status: "succeeded",
  url: `https://sandbox.polar.sh/checkout/${CHECKOUT}`,
};

void test(
  "two Buy tabs keep their own downloads in either return order",
  PAID_ONLY,
  async () => {
    const tabs = await Promise.all(
      [CHECKOUT, crypto.randomUUID()].map(async (id) => {
        const store = storeOn(() =>
          Response.json({ id, url: paid.url }, { status: 201 })
        );
        const response = await runWith(
          store.layer,
          buy(`https://example.test${checkoutHref(firstPaidSlug)}`)
        );
        const body = await sentBody(store.calls[0]);
        assert.ok(isRecord(body) && isRecord(body.metadata));
        const cookie = response.headers.get("Set-Cookie");
        assert.ok(cookie !== null);
        const [key, value] = cookie.split(";")[0].split("=");
        assert.ok(key.length > 0 && value.length > 0);
        return { id, key, value, metadata: body.metadata };
      })
    );
    const jar = new Map(tabs.map(({ key, value }) => [key, value]));
    assert.equal(jar.size, 2);
    const check = async (tab: (typeof tabs)[number]) => {
      const { id, metadata } = tab;
      const answer = polarFor(
        { ...paid, id, metadata },
        {
          orders: {
            body: orderPage([polarOrder("2026-12-05T11:05:00Z", id)]),
            status: 200,
          },
        }
      );
      const { order } = await thank(answer, [
        id,
        jar.get(`${BUYER_COOKIE}_${id}`),
      ]);
      assert.equal(order.portal, PORTAL_LINK);
      const wrong = await thank(answer, [
        id,
        tabs.find((other) => other.id !== id)?.value,
      ]);
      assert.deepEqual(wrong.order, { product: null, portal: null });
    };
    await check(tabs[0]);
    await check(tabs[1]);
    await check(tabs[1]);
    await check(tabs[0]);
  }
);

void test(
  "after paying, the thanks page names the purchase and opens the downloads signed in",
  PAID_ONLY,
  async () => {
    const { calls, logs, order } = await thank(polarFor(paid));
    assert.deepEqual(order, {
      portal: PORTAL_LINK,
      product: nameOf(firstPaidSlug),
    });
    assert.deepEqual(logs, []);
    assert.deepEqual(
      calls.map(({ request }) => [request.method, request.url]),
      [
        ["GET", `https://sandbox-api.polar.sh/v1/checkouts/${CHECKOUT}`],
        [
          "GET",
          "https://sandbox-api.polar.sh/v1/orders/?customer_id=cust-1&limit=2",
        ],
        ["POST", "https://sandbox-api.polar.sh/v1/customer-sessions/"],
      ]
    );
    assert.deepEqual(await sentBody(calls[2]), { customer_id: "cust-1" });
    assert.ok(
      calls.every(
        ({ request }) =>
          request.headers.get("Authorization") === "Bearer polar_oat_test"
      )
    );

    const bundle = await thank(
      polarFor({ ...paid, metadata: { buyer: NONCE, item: "edition-2027" } })
    );
    assert.equal(bundle.order.product, `${STUDIO.store.bundle.name} 2027`);
    const unknown = await thank(
      polarFor({ ...paid, metadata: { buyer: NONCE } })
    );
    assert.equal(unknown.order.product, "Polar's own name");
  }
);

void test(
  "the thanks page opens downloads only for a paid checkout still inside its lifetime",
  PAID_ONLY,
  async () => {
    const none = { portal: null, product: null };
    for (const status of ["open", "confirmed", "expired", "failed"]) {
      // oxlint-disable-next-line no-await-in-loop -- one checkout at a time
      const { order } = await thank(polarFor({ ...paid, status }));
      assert.deepEqual(order, none, status);
    }
    const late = await thank(
      polarFor({ ...paid, expires_at: "2026-12-05T11:59:59Z" })
    );
    assert.deepEqual(late.order, {
      portal: null,
      product: nameOf(firstPaidSlug),
    });
    assert.equal(
      late.calls.length,
      1,
      "no customer session once the checkout has expired"
    );
    // An id that isn't a checkout's, or a deployment without a store, never reaches Polar.
    const invalidCases: readonly (readonly [
      unknown,
      Record<string, string>,
    ])[] = [
      ["c1", STORE],
      [undefined, STORE],
      [["a", "b"], STORE],
      [CHECKOUT, {}],
    ];
    for (const [id, variables] of invalidCases) {
      // oxlint-disable-next-line no-await-in-loop -- one deployment at a time
      const asked = await thank(polarFor(paid), [id, NONCE], variables);
      assert.deepEqual(asked.order, none);
      assert.equal(asked.calls.length, 0);
      assert.deepEqual(asked.logs, []);
    }
  }
);

void test("only the browser that started the checkout gets its downloads opened", async () => {
  const none = { portal: null, product: null };
  // No cookie, or a malformed one: Polar is never asked.
  for (const nonce of [undefined, "", "x; Path=/"]) {
    // oxlint-disable-next-line no-await-in-loop -- one browser at a time
    const asked = await thank(polarFor(paid), [CHECKOUT, nonce]);
    assert.deepEqual(asked.order, none);
    assert.equal(asked.calls.length, 0);
  }
  // Someone else's checkout id, with their own cookie: no name, no session.
  const other = await thank(polarFor(paid), [
    CHECKOUT,
    "11111111-2222-4333-8444-555555555555",
  ]);
  assert.deepEqual(other.order, none);
  assert.equal(other.calls.length, 1);
  // A checkout made without a nonce opens nothing either.
  const bare = await thank(
    polarFor({ ...paid, metadata: { item: firstPaidSlug } })
  );
  assert.deepEqual(bare.order, none);
});

void test(
  "paying with someone else's email never opens their portal",
  PAID_ONLY,
  async () => {
    const named = { portal: null, product: nameOf(firstPaidSlug) };
    const cases: Record<string, unknown> = {
      // Polar filed the checkout under a customer who existed before it.
      "an existing customer": orderPage([polarOrder("2026-01-01T00:00:00Z")]),
      // The customer has bought before: their other orders aren't this buyer's to open.
      "a customer with other orders": orderPage([
        polarOrder("2026-12-05T11:05:00Z"),
        polarOrder("2026-12-05T11:05:00Z", "other"),
      ]),
      "a customer whose order is another checkout's": orderPage([
        polarOrder("2026-12-05T11:05:00Z", "other"),
      ]),
      "an order Polar hasn't listed yet": orderPage([]),
      "a first order among more than one": orderPage(
        [polarOrder("2026-12-05T11:05:00Z")],
        2
      ),
    };
    for (const [name, body] of Object.entries(cases)) {
      // oxlint-disable-next-line no-await-in-loop -- one customer at a time
      const asked = await thank(
        polarFor(paid, { orders: { body, status: 200 } })
      );
      assert.deepEqual(asked.order, named, name);
      assert.deepEqual(asked.logs, [], `${name} is an answer, not a failure`);
      assert.ok(
        !asked.calls.some(({ request }) =>
          request.url.endsWith("/customer-sessions/")
        ),
        `${name} gets no session`
      );
    }
    // A token without orders:read can't tell, so it signs nobody in.
    const scope = await thank(
      polarFor(paid, {
        orders: { body: { detail: "insufficient_scope" }, status: 403 },
      })
    );
    assert.deepEqual(scope.order, named);
    assert.ok(
      !scope.calls.some(({ request }) =>
        request.url.endsWith("/customer-sessions/")
      )
    );
  }
);

void test(
  "when Polar can't help, the thanks page falls back to the portal's sign-in",
  PAID_ONLY,
  async () => {
    const logged: Logged[] = [];
    const missing = await thank(polarFor(null));
    assert.deepEqual(missing.order, { portal: null, product: null });
    logged.push(...missing.logs);
    // A token without customer_sessions:write still names the purchase.
    const scope = await thank(
      polarFor(paid, {
        session: { body: { detail: "insufficient_scope" }, status: 403 },
      })
    );
    assert.deepEqual(scope.order, {
      portal: null,
      product: nameOf(firstPaidSlug),
    });
    logged.push(...scope.logs);
    const insecure = await thank(
      polarFor(paid, {
        session: {
          body: {
            customer_portal_url: "http://polar.sh/x?customer_session_token=t",
          },
          status: 201,
        },
      })
    );
    assert.equal(insecure.order.portal, null);
    logged.push(...insecure.logs);
    const silent = await thank(
      async () => await Promise.reject(new Error("timed out"))
    );
    assert.deepEqual(silent.order, { portal: null, product: null });
    assert.equal(silent.calls.length, 3, "the first ask and two more");
    logged.push(...silent.logs);
    assert.ok(logged.length >= 3);
    // The signed-in link is never logged.
    assert.ok(
      logged.every(({ text }) => !text.includes("customer_session_token")),
      JSON.stringify(logged)
    );
  }
);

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
    /run\(\s*completedOrder\(\s*checkoutId,\s*cookieStore\.get\(buyerCookieName\(checkoutId\)\)\?\.value\s*\?\?\s*cookieStore\.get\(BUYER_COOKIE\)\?\.value\s*\)\s*\)/u
  );
});

void test(
  "when the store can't take an order the buyer gets an answer, not a crash",
  PAID_ONLY,
  async () => {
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
  }
);
