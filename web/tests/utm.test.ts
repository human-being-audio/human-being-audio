import assert from "node:assert/strict";
import { execFileSync } from "node:child_process";
import { readdirSync, readFileSync } from "node:fs";
import path from "node:path";
import { test } from "node:test";

import { Layer } from "effect";
import { FetchHttpClient } from "effect/http";

import { withoutFragment } from "../lib/analytics.ts";
import { PRODUCTS, STUDIO } from "../lib/catalog.ts";
import { checkoutCreate } from "../lib/checkout.ts";
import { BUNDLE, checkoutHref, isOffered, PAID_SLUGS } from "../lib/store.ts";
import { pluginPath } from "../lib/structured-data.ts";
import {
  CREATOR_PREFIX,
  MEDIUMS,
  mediumOf,
  readUtm,
  recallUtm,
  rememberUtm,
  SOURCES,
  trackedLink,
  UTM_KEYS,
  UTM_MAX_LENGTH,
  UTM_STORAGE_KEY,
  withUtm,
} from "../lib/utm.ts";
import { analyticsWith } from "../server/analytics.ts";
import { startCheckout } from "../server/checkout.ts";
import { PolarLive } from "../server/polar.ts";
import { environment, fakeFetch, runWith } from "./effect.ts";
import { PAID_ONLY } from "./listing.ts";

const ORIGIN = "https://humanbeingaudio.com";

const memoryStore = (): Pick<Storage, "getItem" | "setItem"> => {
  const items = new Map<string, string>();
  return {
    getItem: (key) => items.get(key) ?? null,
    setItem: (key, value) => {
      items.set(key, value);
    },
  };
};

void test("a visit's utm_* are read as sent, and a visit without them has none", () => {
  assert.deepEqual(
    readUtm(
      new URLSearchParams(
        "utm_source=kvr&utm_medium=listing&utm_campaign=bundle&ref=x"
      )
    ),
    { utm_campaign: "bundle", utm_medium: "listing", utm_source: "kvr" }
  );
  assert.equal(readUtm(new URLSearchParams("ref=x&item=bundle")), null);
  assert.equal(readUtm(new URLSearchParams("utm_source=%20%20")), null);
  assert.deepEqual(
    readUtm(
      new URLSearchParams({
        utm_source: "Spring Sale / FB",
        utm_term: "x".repeat(UTM_MAX_LENGTH + 1),
      })
    ),
    { utm_source: "Spring Sale / FB" }
  );
});

void test("a Buy link takes the visit's utm_* unless it names its own", () => {
  const utm = { utm_campaign: "y", utm_medium: "x", utm_source: "test" };
  assert.equal(
    withUtm(`${ORIGIN}${checkoutHref(BUNDLE)}`, utm),
    `${ORIGIN}/api/checkout?item=bundle&utm_source=test&utm_medium=x&utm_campaign=y`
  );
  const own = `${ORIGIN}/api/checkout?item=bundle&utm_source=newsletter`;
  assert.equal(withUtm(own, utm), own);
});

void test("the tab keeps the landing page's utm_* until a later landing brings its own", () => {
  const store = memoryStore();
  assert.equal(recallUtm(store), null);
  rememberUtm("", store);
  assert.equal(recallUtm(store), null);
  rememberUtm(
    "?utm_source=youtube&utm_medium=video&utm_campaign=nitride",
    store
  );
  rememberUtm("?page=2", store);
  assert.deepEqual(recallUtm(store), {
    utm_campaign: "nitride",
    utm_medium: "video",
    utm_source: "youtube",
  });
  rememberUtm("?utm_source=newsletter", store);
  assert.deepEqual(recallUtm(store), { utm_source: "newsletter" });
  store.setItem(UTM_STORAGE_KEY, "{not json");
  assert.equal(recallUtm(store), null);
  store.setItem(UTM_STORAGE_KEY, JSON.stringify({ item: "x", utm_term: 3 }));
  assert.equal(recallUtm(store), null);
});

void test("tracked links follow the scheme, and a source outside it is refused", () => {
  for (const [source, medium] of Object.entries(SOURCES)) {
    assert.ok(MEDIUMS.includes(medium), source);
    assert.equal(mediumOf(source), medium);
  }
  assert.equal(mediumOf(`${CREATOR_PREFIX}jane-doe`), "referral");
  assert.equal(mediumOf(CREATOR_PREFIX), null);
  assert.equal(mediumOf("facebook"), null);
  assert.equal(
    trackedLink(
      {
        campaign: "launch-nitride",
        path: "/plugins/nitride",
        source: "youtube",
      },
      ORIGIN
    ),
    `${ORIGIN}/plugins/nitride?utm_source=youtube&utm_medium=video&utm_campaign=launch-nitride`
  );
  assert.equal(
    trackedLink(
      {
        campaign: "bundle",
        content: "header",
        path: "/#buy",
        source: "newsletter",
      },
      ORIGIN
    ),
    `${ORIGIN}/?utm_source=newsletter&utm_medium=email&utm_campaign=bundle&utm_content=header#buy`
  );
  assert.throws(
    () => trackedLink({ campaign: "x", path: "/", source: "Youtube" }, ORIGIN),
    /not in the scheme/u
  );
  assert.throws(
    () =>
      trackedLink(
        { campaign: "Launch Nitride", path: "/", source: "youtube" },
        ORIGIN
      ),
    /utm_campaign/u
  );
});

void test("analytics keep a page view's utm_* so Vercel can read where a visit came from", () => {
  const url = `${ORIGIN}/plugins/nitride?utm_source=youtube&utm_medium=video&utm_campaign=nitride`;
  assert.deepEqual(withoutFragment({ type: "pageview", url: `${url}#a` }), {
    type: "pageview",
    url,
  });
});

const app = new URL("../app/", import.meta.url);
const anchors = readdirSync(app, { encoding: "utf-8", recursive: true })
  .filter((file) => file.endsWith(".tsx"))
  .flatMap((file) =>
    [...readFileSync(new URL(file, app), "utf-8").matchAll(/<a\b[^>]*>/gu)].map(
      ([tag]) => ({ file: file.split(path.sep).join("/"), tag })
    )
  );
const BUY_HREF = /href=\{(?:checkoutHref\([^)]*\)|buy|bundle)\}/u;
const DOWNLOAD_HREF = /href=\{asset\.url\}|releases\/download\//u;

void test("every Buy and download link carries what the analytics count it by", () => {
  const buys = anchors.filter(({ tag }) => BUY_HREF.test(tag));
  const downloads = anchors.filter(({ tag }) => DOWNLOAD_HREF.test(tag));
  assert.ok(buys.length >= 5, `found ${buys.length} Buy links`);
  assert.ok(downloads.length >= 2, `found ${downloads.length} download links`);
  for (const { file, tag } of buys) {
    assert.match(
      tag,
      /data-track="buy"/u,
      `app/${file}: a link to /api/checkout needs data-track="buy" and data-product, or its clicks aren't counted and it carries no utm_* to the order: ${tag}`
    );
    assert.match(tag, /data-product=\{/u, `app/${file}: ${tag}`);
  }
  for (const { file, tag } of downloads) {
    for (const attribute of [
      /data-track="download"/u,
      /data-product=\{/u,
      /data-os=\{/u,
    ]) {
      assert.match(
        tag,
        attribute,
        `app/${file}: a download link needs data-track="download", data-product and data-os, or free-to-paid can't be worked out: ${tag}`
      );
    }
  }
  for (const { file, tag } of anchors.filter(({ tag: a }) =>
    a.includes("data-track=")
  )) {
    assert.ok(
      BUY_HREF.test(tag) || DOWNLOAD_HREF.test(tag),
      `app/${file}: a counted link that is neither a Buy nor a download: ${tag}`
    );
  }
});

const isRecord = (value: unknown): value is Record<string, unknown> =>
  typeof value === "object" && value !== null;

void test("a checkout puts the visit's utm_* in the metadata Polar copies to the order", () => {
  const body = checkoutCreate({
    item: BUNDLE,
    nonce: "n1",
    origin: ORIGIN,
    productId: "prod-1",
    utm: { utm_campaign: "y", utm_medium: "x", utm_source: "test" },
  });
  assert.deepEqual(body.metadata, {
    buyer: "n1",
    item: BUNDLE,
    utm_campaign: "y",
    utm_medium: "x",
    utm_source: "test",
  });
});

void test(
  "/api/checkout takes a link's utm_* to Polar and counts the checkout by its source",
  PAID_ONLY,
  async () => {
    const [slug] = PAID_SLUGS;
    assert.ok(slug !== undefined);
    const counted: unknown[] = [];
    const polar = fakeFetch(() =>
      Response.json(
        { id: "c1", url: "https://sandbox.polar.sh/checkout/c1" },
        { status: 201 }
      )
    );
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
          polar.layer,
          environment({
            POLAR_ACCESS_TOKEN: "polar_oat_test",
            POLAR_PRODUCT_IDS: JSON.stringify({ [slug]: "prod-1" }),
          })
        )
      )
    );
    const tracked = `${checkoutHref(slug)}&utm_source=test&utm_medium=x&utm_campaign=y&utm_term=${"x".repeat(UTM_MAX_LENGTH + 1)}`;
    const response = await runWith(
      layer,
      startCheckout(new Request(`${ORIGIN}${tracked}`))
    );
    assert.equal(response.status, 303);
    await runWith(
      layer,
      startCheckout(new Request(`${ORIGIN}${checkoutHref(slug)}`))
    );
    const [first, bare] = await Promise.all(
      polar.calls.map(
        async ({ request }) => (await request.clone().json()) as unknown
      )
    );
    assert.ok(isRecord(first) && isRecord(first.metadata));
    const sent: Record<string, string> = {
      utm_campaign: "y",
      utm_medium: "x",
      utm_source: "test",
    };
    for (const key of UTM_KEYS) {
      assert.equal(first.metadata[key], sent[key], key);
    }
    assert.deepEqual(counted, [
      ["checkout_started", { product: slug, source: "test" }],
      ["checkout_started", { product: slug }],
    ]);
    assert.ok(isRecord(bare) && isRecord(bare.metadata));
    assert.deepEqual(
      Object.keys(bare.metadata).filter((key) => key.startsWith("utm_")),
      []
    );
  }
);

void test("the links script prints one tracked link to the bundle and each plugin per channel", () => {
  const out = execFileSync(
    process.execPath,
    [
      // The script lists what this run lists: tests/paid-listed.ts, when npm test loads it.
      ...process.execArgv.filter((arg) => arg.startsWith("--import=")),
      new URL("../scripts/tracked-links.ts", import.meta.url).pathname,
      "--source",
      "youtube",
    ],
    { encoding: "utf-8" }
  );
  const lines = out.trim().split("\n");
  assert.equal(lines[0], "## youtube (video)");
  const urls = lines
    .slice(1)
    .map((line) => new URL(line.split(/\s+/u).at(-1) ?? ""));
  // The bundle's link leads while the site offers it.
  const bundle = isOffered(BUNDLE) ? 1 : 0;
  assert.equal(urls.length, PRODUCTS.length + bundle);
  for (const url of urls) {
    assert.equal(url.origin, new URL(STUDIO.website).origin);
    assert.equal(url.searchParams.get("utm_source"), "youtube");
    assert.equal(url.searchParams.get("utm_medium"), "video");
  }
  assert.deepEqual(
    urls.slice(bundle).map((url) => url.pathname),
    PRODUCTS.map(({ slug }) => pluginPath(slug))
  );
});
