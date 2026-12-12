import assert from "node:assert/strict";
import { test } from "node:test";

import { createElement } from "react";
import { renderToStaticMarkup } from "react-dom/server";

import { GET as getLogo } from "../app/logo.png/route.ts";
import { buildSitemap } from "../app/sitemap.ts";
import StudioChannels from "../app/studio-channels.ts";
import {
  PRODUCTS,
  PRODUCTS_BY_SLUG,
  STUDIO,
  STUDIO_CHANNELS,
} from "../lib/catalog.ts";
import { UPDATED } from "../lib/legal.ts";
import { readCatalog } from "../lib/releases.ts";
import type { ProductRelease } from "../lib/releases.ts";
import {
  organizationJsonLd,
  organizationSameAs,
  pluginPath,
  productJsonLd,
} from "../lib/structured-data.ts";

const sha = "a".repeat(40);
const digest = "b".repeat(64);

const makeReleaseRow = (version: string, publishedAt: string) => {
  const slug = "tract-form" as const;
  const tag = `${slug}/v${version}`;
  const stem = `Tract-Form-${version}`;
  const prefix = `${STUDIO.repository}/releases/download/${encodeURIComponent(tag)}/`;
  const files = {
    linux: `${stem}-ubuntu-26.04-x86_64.tar.gz`,
    macos: `${stem}.pkg`,
    windows: `${stem}-windows-x64.exe`,
  };
  return {
    record: {
      downloads: {
        linux: { bytes: 4, file: files.linux, sha256: digest },
        macos: { bytes: 4, file: files.macos, sha256: digest },
        windows: { bytes: 4, file: files.windows, sha256: digest },
      },
      product: slug,
      source: sha,
      version,
    },
    row: {
      assets: [
        { browser_download_url: `${prefix}release.json`, name: "release.json" },
      ],
      published_at: publishedAt,
      tag_name: tag,
      target_commitish: sha,
    },
  };
};

void test("readCatalog tracks firstDate from the earliest public release and date from the latest", async () => {
  const first = makeReleaseRow("1.0.0", "2026-09-14T10:00:00Z");
  const middle = makeReleaseRow("1.1.0", "2026-10-20T10:00:00Z");
  const latest = makeReleaseRow("2.1.3", "2026-12-06T08:00:00Z");
  const draftEarlier = {
    ...makeReleaseRow("0.9.0", "2026-01-01T00:00:00Z").row,
    draft: true,
  };
  const { releases } = await readCatalog(async (url) => {
    if (url.startsWith("https://api.github.com/")) {
      return await Promise.resolve([
        latest.row,
        draftEarlier,
        first.row,
        middle.row,
      ]);
    }
    return await Promise.resolve(latest.record);
  });
  assert.equal(releases.length, 1);
  assert.equal(releases[0]?.version, "2.1.3");
  assert.equal(releases[0]?.firstDate, "2026-09-14");
  assert.equal(releases[0]?.date, "2026-12-06");
});

void test("a channel listed in STUDIO_CHANNELS is linked in the footer and named in the Organization's sameAs", () => {
  const discord = { href: "https://discord.gg/example", name: "Discord" };
  const footer = (channels?: readonly (typeof discord)[]) =>
    renderToStaticMarkup(
      createElement(StudioChannels, channels === undefined ? {} : { channels })
    );
  assert.equal(footer([]), "");
  assert.deepEqual(organizationSameAs([]), [STUDIO.repository]);
  assert.equal(footer([discord]), `<a href="${discord.href}">Discord ↗</a>`);
  assert.deepEqual(organizationSameAs([discord]), [
    STUDIO.repository,
    discord.href,
  ]);
  // The site itself renders the canonical list: every channel listed there, and nothing else.
  assert.equal(
    footer(),
    STUDIO_CHANNELS.map(
      ({ href, name }) => `<a href="${href}">${name} ↗</a>`
    ).join("")
  );
  assert.deepEqual(organizationSameAs(), [
    STUDIO.repository,
    ...STUDIO_CHANNELS.map(({ href }) => href),
  ]);
});

void test("organizationJsonLd exposes logo ImageObject and studio sameAs, and /logo.png serves a valid PNG", async () => {
  const org = organizationJsonLd();
  assert.equal(org["@context"], "https://schema.org");
  assert.equal(org["@type"], "Organization");
  assert.equal(org.name, STUDIO.publisher);
  assert.equal(org.url, STUDIO.website);
  assert.deepEqual(org.sameAs, organizationSameAs());
  assert.deepEqual(org.logo, {
    "@type": "ImageObject",
    height: 192,
    url: new URL("/logo.png", STUDIO.website).href,
    width: 192,
  });

  const response = getLogo();
  assert.equal(response.status, 200);
  assert.equal(response.headers.get("content-type"), "image/png");
  const bytes = new Uint8Array(await response.arrayBuffer());
  assert.deepEqual(bytes.slice(0, 4), new Uint8Array([0x89, 0x50, 0x4e, 0x47]));
});

void test("productJsonLd emits Offer availability, first-release datePublished, latest dateModified, and no fake ratings", () => {
  const product = PRODUCTS_BY_SLUG["tract-form"];
  assert.equal(product.tier, "paid");
  const release: ProductRelease = {
    date: "2026-12-06",
    downloads: [],
    firstDate: "2026-09-14",
    product: "tract-form",
    url: `${STUDIO.repository}/releases/tag/tract-form/v2.1.3`,
    version: "2.1.3",
  };
  const released = productJsonLd(
    product,
    release,
    "/plugins/tract-form/share-card.png"
  );
  assert.equal(released.datePublished, "2026-09-14");
  assert.equal(released.dateModified, "2026-12-06");
  assert.equal(released.aggregateRating, undefined);
  assert.deepEqual(released.offers, {
    "@type": "Offer",
    availability: "https://schema.org/InStock",
    price: String(product.price),
    priceCurrency: STUDIO.store.currency,
    url: new URL(pluginPath(product.slug), STUDIO.website).href,
  });
  assert.deepEqual(released.publisher, {
    "@id": new URL("/#organization", STUDIO.website).href,
    "@type": "Organization",
    logo: {
      "@type": "ImageObject",
      height: 192,
      url: new URL("/logo.png", STUDIO.website).href,
      width: 192,
    },
    name: STUDIO.publisher,
    sameAs: organizationSameAs(),
    url: STUDIO.website,
  });

  // With no release there is nothing to buy, and nothing is sold as a pre-order.
  const unreleased = productJsonLd(product, undefined, undefined);
  assert.equal(unreleased.datePublished, undefined);
  assert.equal(unreleased.dateModified, undefined);
  assert.equal(unreleased.offers, undefined);
  assert.doesNotMatch(JSON.stringify(unreleased), /PreOrder/u);

  // While the release feed can't be read, Buy stays, and so does the offer.
  const outage = productJsonLd(product, undefined, undefined, true);
  assert.deepEqual(outage.offers, released.offers);
});

void test("buildSitemap populates lastModified from each product's newest release and policy dates", () => {
  const releases: ProductRelease[] = [
    {
      date: "2026-12-04",
      downloads: [],
      firstDate: "2026-09-01",
      product: "livecut-redux",
      url: `${STUDIO.repository}/releases/tag/livecut-redux/v2.1.3`,
      version: "2.1.3",
    },
    {
      date: "2026-12-06",
      downloads: [],
      firstDate: "2026-09-14",
      product: "tract-form",
      url: `${STUDIO.repository}/releases/tag/tract-form/v2.1.3`,
      version: "2.1.3",
    },
  ];
  const entries = buildSitemap(releases);
  const byPath = new Map(
    entries.map((entry) => [new URL(entry.url).pathname, entry])
  );
  assert.equal(byPath.get("/")?.lastModified, "2026-12-06");
  assert.equal(
    byPath.get("/plugins/livecut-redux")?.lastModified,
    "2026-12-04"
  );
  assert.equal(
    byPath.get("/plugins/livecut-redux/manual")?.lastModified,
    "2026-12-04"
  );
  assert.equal(byPath.get("/plugins/tract-form")?.lastModified, "2026-12-06");
  assert.equal(byPath.get("/plugins/pole-field")?.lastModified, undefined);
  assert.equal(byPath.get("/terms")?.lastModified, UPDATED.terms);
  assert.equal(byPath.get("/privacy")?.lastModified, UPDATED.privacy);
  assert.ok(entries.length >= PRODUCTS.length * 2 + 7);
});
