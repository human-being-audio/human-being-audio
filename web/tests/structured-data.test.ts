import assert from "node:assert/strict";
import { test } from "node:test";

import { Layer } from "effect";
import { FetchHttpClient } from "effect/http";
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
import { FOUNDER, UPDATED } from "../lib/legal.ts";
import type { ProductRelease } from "../lib/releases.ts";
import { buildSitemap } from "../lib/sitemap.ts";
import {
  aboutJsonLd,
  breadcrumbJsonLd,
  breadcrumbTrailJsonLd,
  bundleJsonLd,
  contactPageJsonLd,
  courseJsonLd,
  faqJsonLd,
  FIELD_GUIDE_UPLOAD_DATE,
  founderPerson,
  ISO_DATETIME_WITH_TIMEZONE,
  learnHubJsonLd,
  lessonJsonLd,
  manualJsonLd,
  organizationJsonLd,
  organizationSameAs,
  pluginPath,
  productJsonLd,
  softwareId,
  videoJsonLd,
  websiteJsonLd,
} from "../lib/structured-data.ts";
import { GithubLive } from "../server/github.ts";
import { readReleasesForSitemap } from "../server/releases.ts";
import {
  after,
  capturedLogs,
  environment,
  fakeFetch,
  runWith,
} from "./effect.ts";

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

void test("productJsonLd gates paid offers on store sales, enriches SoftwareApplication, and never emits fake ratings", () => {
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
    "/plugins/tract-form/share-card.png",
    {
      screenshots: ["/media/tract-form/gallery/01-mouthprint.webp"],
      sold: true,
    }
  );
  const withAax = productJsonLd(product, { ...release, aax: true }, undefined);
  assert.match(
    String(withAax.softwareRequirements),
    /AAX Native .*Pro Tools on macOS and Windows/u
  );
  assert.equal(released["@id"], softwareId("tract-form"));
  assert.equal(released.datePublished, "2026-09-14");
  assert.equal(released.dateModified, "2026-12-06");
  assert.equal(released.aggregateRating, undefined);
  assert.deepEqual(
    released.featureList,
    product.features.map(([t]) => t)
  );
  assert.deepEqual(released.screenshot, [
    new URL("/media/tract-form/gallery/01-mouthprint.webp", STUDIO.website)
      .href,
  ]);
  assert.deepEqual(released.softwareHelp, {
    "@type": "CreativeWork",
    url: new URL("/plugins/tract-form/manual", STUDIO.website).href,
  });
  assert.equal(
    released.releaseNotes,
    new URL("/plugins/tract-form/changelog", STUDIO.website).href
  );
  assert.equal(
    released.softwareRequirements,
    "VST3, Audio Unit (macOS), CLAP, or standalone host"
  );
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
    founder: founderPerson,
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

  // Paid plug-ins never claim InStock when this deployment cannot sell them.
  assert.equal(
    productJsonLd(product, release, undefined, { sold: false }).offers,
    undefined
  );
  assert.equal(
    productJsonLd(product, undefined, undefined, {
      sold: false,
      unavailable: true,
    }).offers,
    undefined
  );

  // Paid plug-ins never expose a direct free downloadUrl.
  assert.equal(released.downloadUrl, undefined);

  // Free plug-ins expose downloadUrl and $0 offer once released, regardless of store config.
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
  assert.deepEqual(freeLd.offers, {
    "@type": "Offer",
    availability: "https://schema.org/InStock",
    price: "0",
    priceCurrency: STUDIO.store.currency,
    url: new URL(pluginPath(freeProduct.slug), STUDIO.website).href,
  });
  assert.equal(
    productJsonLd(freeProduct, undefined, undefined).downloadUrl,
    undefined
  );

  // With no release there is nothing to buy, and nothing is sold as a pre-order.
  const unreleased = productJsonLd(product, undefined, undefined, {
    sold: true,
  });
  assert.equal(unreleased.datePublished, undefined);
  assert.equal(unreleased.dateModified, undefined);
  assert.equal(unreleased.offers, undefined);
  assert.doesNotMatch(JSON.stringify(unreleased), /PreOrder/u);

  // While the release feed can't be read, Buy stays for sold products, and so does the offer.
  const outage = productJsonLd(product, undefined, undefined, {
    sold: true,
    unavailable: true,
  });
  assert.deepEqual(outage.offers, released.offers);
});

void test("expanded Schema.org builders emit WebSite, Product bundle, FAQPage, TechArticle, Course, LearningResource, AboutPage and ContactPage", () => {
  const site = websiteJsonLd();
  assert.equal(site["@type"], "WebSite");
  assert.equal(site.alternateName, "HBA");

  const bundle = bundleJsonLd({
    description: "Every paid plugin in 2027.",
    includedSlugs: ["tract-form", "lumenverb"],
    name: "All Plugins 2027",
    price: 79,
  });
  assert.equal(bundle["@type"], "Product");
  assert.deepEqual(bundle.isRelatedTo, [
    { "@id": softwareId("tract-form") },
    { "@id": softwareId("lumenverb") },
  ]);

  const faq = faqJsonLd([{ answer: "Yes.", question: "Offline?" }]);
  assert.equal(faq["@type"], "FAQPage");
  assert.deepEqual(faq.mainEntity, [
    {
      "@type": "Question",
      acceptedAnswer: { "@type": "Answer", text: "Yes." },
      name: "Offline?",
    },
  ]);

  const manual = manualJsonLd({
    description: "Sendust manual.",
    name: "Sendust",
    slug: "sendust",
    title: "Sendust manual",
  });
  assert.equal(manual["@type"], "TechArticle");
  assert.equal(
    manual.url,
    new URL("/plugins/sendust/manual", STUDIO.website).href
  );

  const hub = learnHubJsonLd(
    [
      {
        description: "Talk.",
        name: "Make one note talk",
        path: "/learn/pole-field",
      },
    ],
    "Guides."
  );
  assert.equal(hub["@type"], "CollectionPage");

  const course = courseJsonLd([
    {
      description: "Drums.",
      name: "Can you hear 15 ms?",
      path: "/learn/blind-corner/drums",
    },
  ]);
  assert.equal(course["@type"], "Course");

  const lesson = lessonJsonLd({
    aboutSlugs: ["pole-field"],
    description: "Filter talk.",
    educationalLevel: "Beginner to Intermediate",
    name: "Make one note talk · Pole Field",
    path: "/learn/pole-field",
    teaches: "Filter movement",
  });
  assert.equal(lesson["@type"], "LearningResource");

  const about = aboutJsonLd("/about", "About Human Being Audio", "Note.");
  assert.equal(about["@type"], "AboutPage");
  assert.deepEqual(about.author, {
    "@id": new URL("/about#founder", STUDIO.website).href,
    "@type": "Person",
    name: FOUNDER,
    url: new URL("/about", STUDIO.website).href,
  });

  const contact = contactPageJsonLd("support@example.test", "Help.");
  assert.equal(contact["@type"], "ContactPage");
});

void test("buildSitemap populates lastModified, images, videos and canonical brand URLs", () => {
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
      product: "sendust",
      url: `${STUDIO.repository}/releases/tag/sendust/v2.1.3`,
      version: "2.1.3",
    },
  ];
  const entries = buildSitemap(releases);
  const byPath = new Map(
    entries.map((entry) => [new URL(entry.url).pathname, entry])
  );
  const entryAt = (route: string) => {
    const found = byPath.get(route);
    assert.ok(found !== undefined, `missing sitemap entry for ${route}`);
    return found;
  };
  for (const [route, expectedDate] of [
    ["/", "2026-12-06"],
    ["/plugins", "2026-12-06"],
    ["/press", "2026-12-06"],
    ["/learn", FIELD_GUIDE_UPLOAD_DATE],
    ["/learn/pole-field", FIELD_GUIDE_UPLOAD_DATE],
    ["/plugins/livecut-redux", "2026-12-04"],
    ["/plugins/livecut-redux/manual", "2026-12-04"],
    ["/plugins/sendust", "2026-12-06"],
    ["/terms", UPDATED.terms],
    ["/privacy", UPDATED.privacy],
  ] as const) {
    assert.equal(entryAt(route).lastModified, expectedDate, route);
  }
  assert.equal(entryAt("/learn/pole-field").videos?.length, 1);
  assert.equal(entryAt("/learn/pole-field").images?.length, 1);
  assert.equal(entryAt("/plugins/livecut-redux").videos?.length, 1);
  assert.ok((entryAt("/plugins/livecut-redux").images?.length ?? 0) >= 8);
  assert.equal(entryAt("/plugins/pole-field").lastModified, undefined);
  for (const route of ["/support", "/about", "/faq", "/how-we-build"]) {
    assert.ok(entryAt(route).lastModified !== undefined, route);
  }
  assert.ok(entries.length >= PRODUCTS.length * 2 + 7);
});

void test("readReleasesForSitemap dies on GitHub outage during ISR so cached lastmod stays, but degrades cleanly during next build", async () => {
  const failingGithub = fakeFetch(() => new Response("down", { status: 503 }));
  const makeLayer = (variables: Record<string, string>) => {
    const logs = capturedLogs();
    const layer = GithubLive.pipe(
      Layer.provideMerge(
        Layer.mergeAll(
          FetchHttpClient.layer,
          failingGithub.layer,
          environment(variables),
          logs.layer
        )
      )
    );
    return { layer, logs };
  };

  const live = makeLayer({});
  await assert.rejects(
    async () =>
      await runWith(
        live.layer,
        readReleasesForSitemap.pipe(after("30 seconds"))
      )
  );
  assert.ok(
    live.logs.logs.some((entry) =>
      entry.text.includes("keeping cached snapshot")
    )
  );

  const build = makeLayer({ NEXT_PHASE: "phase-production-build" });
  const buildReleases = await runWith(
    build.layer,
    readReleasesForSitemap.pipe(after("30 seconds"))
  );
  assert.deepEqual(buildReleases, []);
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
