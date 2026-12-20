import assert from "node:assert/strict";
import { test } from "node:test";

import { createElement } from "react";
import { renderToStaticMarkup } from "react-dom/server";

import { GET as getLogo } from "../app/logo.png/route.ts";
import StudioChannels from "../app/studio-channels.ts";
import {
  PRODUCTS,
  PRODUCTS_BY_SLUG,
  STUDIO,
  STUDIO_CHANNELS,
} from "../lib/catalog.ts";
import { UPDATED } from "../lib/legal.ts";
import type { ProductRelease } from "../lib/releases.ts";
import { buildSitemap } from "../lib/sitemap.ts";
import {
  breadcrumbJsonLd,
  breadcrumbTrailJsonLd,
  FIELD_GUIDE_UPLOAD_DATE,
  ISO_DATETIME_WITH_TIMEZONE,
  organizationJsonLd,
  organizationSameAs,
  pluginPath,
  productJsonLd,
  videoJsonLd,
} from "../lib/structured-data.ts";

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

  // Paid plug-ins never expose a direct free downloadUrl.
  assert.equal(released.downloadUrl, undefined);

  // Free plug-ins expose downloadUrl once released.
  const freeProduct = PRODUCTS_BY_SLUG["livecut-redux"];
  assert.equal(freeProduct.tier, "free");
  const freeRelease: ProductRelease = {
    date: "2026-12-15",
    downloads: [],
    firstDate: "2026-10-01",
    product: "livecut-redux",
    url: `${STUDIO.repository}/releases/tag/livecut-redux/v2.3.4`,
    version: "2.3.4",
  };
  const freeLd = productJsonLd(
    freeProduct,
    freeRelease,
    "/plugins/livecut-redux/share-card.png"
  );
  assert.equal(freeLd.downloadUrl, freeRelease.url);
  assert.equal(
    productJsonLd(freeProduct, undefined, undefined).downloadUrl,
    undefined
  );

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
      product: "remanence",
      url: `${STUDIO.repository}/releases/tag/remanence/v2.1.3`,
      version: "2.1.3",
    },
  ];
  const entries = buildSitemap(releases);
  const byPath = new Map(
    entries.map((entry) => [new URL(entry.url).pathname, entry])
  );
  assert.equal(byPath.get("/")?.lastModified, "2026-12-06");
  assert.equal(byPath.get("/plugins")?.lastModified, "2026-12-06");
  assert.equal(
    byPath.get("/plugins/livecut-redux")?.lastModified,
    "2026-12-04"
  );
  assert.equal(
    byPath.get("/plugins/livecut-redux/manual")?.lastModified,
    "2026-12-04"
  );
  assert.equal(byPath.get("/plugins/remanence")?.lastModified, "2026-12-06");
  assert.equal(byPath.get("/plugins/pole-field")?.lastModified, undefined);
  assert.equal(byPath.get("/terms")?.lastModified, UPDATED.terms);
  assert.equal(byPath.get("/privacy")?.lastModified, UPDATED.privacy);
  assert.ok(entries.length >= PRODUCTS.length * 2 + 7);
});

void test("breadcrumbJsonLd starts with Home and videoJsonLd formats ISO duration, timezone uploadDate and Clip key moments", () => {
  const crumbs = breadcrumbJsonLd(PRODUCTS_BY_SLUG["tract-form"]);
  assert.deepEqual(crumbs.itemListElement, [
    {
      "@type": "ListItem",
      item: new URL("/", STUDIO.website).href,
      name: "Home",
      position: 1,
    },
    {
      "@type": "ListItem",
      item: new URL("/plugins", STUDIO.website).href,
      name: "Plugins",
      position: 2,
    },
    {
      "@type": "ListItem",
      item: new URL("/plugins/tract-form", STUDIO.website).href,
      name: "Tract Form",
      position: 3,
    },
  ]);

  const manualCrumbs = breadcrumbTrailJsonLd([
    { name: "Home", path: "/" },
    { name: "Plugins", path: "/plugins" },
    { name: "Pole Field", path: "/plugins/pole-field" },
    { name: "Manual", path: "/plugins/pole-field/manual" },
  ]);
  assert.deepEqual(manualCrumbs.itemListElement, [
    {
      "@type": "ListItem",
      item: new URL("/", STUDIO.website).href,
      name: "Home",
      position: 1,
    },
    {
      "@type": "ListItem",
      item: new URL("/plugins", STUDIO.website).href,
      name: "Plugins",
      position: 2,
    },
    {
      "@type": "ListItem",
      item: new URL("/plugins/pole-field", STUDIO.website).href,
      name: "Pole Field",
      position: 3,
    },
    {
      "@type": "ListItem",
      item: new URL("/plugins/pole-field/manual", STUDIO.website).href,
      name: "Manual",
      position: 4,
    },
  ]);

  assert.match(FIELD_GUIDE_UPLOAD_DATE, ISO_DATETIME_WITH_TIMEZONE);

  const video = videoJsonLd({
    chapters: [
      { seconds: 0, title: "Intro" },
      { seconds: 12, title: "Bass rhythm" },
      { seconds: 38, title: "Drag into Live" },
    ],
    contentUrl: "/learn/pole-field/film.mp4",
    description: "Make one note talk.",
    durationSeconds: 95,
    name: "Make one note talk · Pole Field",
    pageUrl: "/learn/pole-field",
    thumbnailUrl: "/learn/pole-field/poster.webp",
    uploadDate: FIELD_GUIDE_UPLOAD_DATE,
  });
  assert.equal(video["@type"], "VideoObject");
  assert.equal(video.duration, "PT1M35S");
  assert.equal(video.inLanguage, "en");
  assert.equal(
    video.contentUrl,
    new URL("/learn/pole-field/film.mp4", STUDIO.website).href
  );
  assert.equal(
    video.thumbnailUrl,
    new URL("/learn/pole-field/poster.webp", STUDIO.website).href
  );
  assert.equal(video.uploadDate, FIELD_GUIDE_UPLOAD_DATE);
  assert.deepEqual(video.hasPart, [
    {
      "@type": "Clip",
      endOffset: 12,
      name: "Intro",
      startOffset: 0,
      url: new URL("/learn/pole-field#t=0", STUDIO.website).href,
    },
    {
      "@type": "Clip",
      endOffset: 38,
      name: "Bass rhythm",
      startOffset: 12,
      url: new URL("/learn/pole-field#t=12", STUDIO.website).href,
    },
    {
      "@type": "Clip",
      endOffset: 95,
      name: "Drag into Live",
      startOffset: 38,
      url: new URL("/learn/pole-field#t=38", STUDIO.website).href,
    },
  ]);
});
