import assert from "node:assert/strict";
import { test } from "node:test";

import {
  isProductSlug,
  isReleasedSlug,
  PRODUCTS,
  RELEASED_PRODUCTS,
  STUDIO,
} from "../lib/catalog.ts";
import {
  ALL_COLLECTIONS,
  collectionPath,
  isCollectionStocked,
  relatedProducts,
  resolveCollection,
  STOCKED_COLLECTIONS,
} from "../lib/collections.ts";
import { LISTED_GUIDE } from "../lib/guide.ts";
import { PAID_PRODUCTS_LISTED } from "../lib/listing.ts";
import {
  MAX_DESCRIPTION_LENGTH,
  MAX_TITLE_LENGTH,
  pageMeta,
  TITLE_SUFFIX,
} from "../lib/metadata.ts";
import { buildSitemap } from "../lib/sitemap.ts";
import {
  collectionPageJsonLd,
  FIELD_GUIDE_UPLOAD_DATE,
} from "../lib/structured-data.ts";
import nextConfig from "../next.config.ts";

void test("every collection hub meets snippet budgets, has no slug collision and stocks dynamically by listing state", () => {
  const seen = new Set<string>();
  const productSlugs = new Set<string>(
    RELEASED_PRODUCTS.map(({ slug }) => slug)
  );
  for (const collection of ALL_COLLECTIONS) {
    assert.ok(!seen.has(collection.slug), `duplicate slug ${collection.slug}`);
    seen.add(collection.slug);
    assert.ok(
      !productSlugs.has(collection.slug),
      `collection slug ${collection.slug} collides with a product slug`
    );
    for (const { description, title } of [
      collection,
      ...(collection.whileFree === undefined ? [] : [collection.whileFree]),
    ]) {
      const fullTitle = `${title}${TITLE_SUFFIX}`;
      assert.ok(
        fullTitle.length <= MAX_TITLE_LENGTH,
        `${collection.slug}: title "${fullTitle}" exceeds ${MAX_TITLE_LENGTH} chars`
      );
      assert.ok(
        description.length >= 120 &&
          description.length <= MAX_DESCRIPTION_LENGTH,
        `${collection.slug}: description length ${description.length} outside 120..${MAX_DESCRIPTION_LENGTH}`
      );
      for (const term of ["VST3", "CLAP", "AAX", "macOS", "Windows", "Linux"]) {
        assert.ok(
          description.includes(term),
          `${collection.slug}: description missing "${term}"`
        );
      }
    }
  }

  const freeHub = resolveCollection("free");
  assert.ok(freeHub !== undefined);
  assert.equal(
    freeHub.products.length,
    PRODUCTS.filter((p) => p.tier === "free").length
  );

  const sitemapPaths = new Set(
    buildSitemap([]).map(({ url }) => new URL(url).pathname)
  );
  for (const stocked of STOCKED_COLLECTIONS) {
    assert.ok(stocked.products.length > 0, stocked.slug);
    assert.ok(sitemapPaths.has(collectionPath(stocked.slug)), stocked.slug);
  }

  if (PAID_PRODUCTS_LISTED) {
    assert.equal(STOCKED_COLLECTIONS.length, ALL_COLLECTIONS.length);
    for (const slug of ["synths", "bass", "spectral", "mix"] as const) {
      assert.ok(isCollectionStocked(slug), slug);
      assert.ok(sitemapPaths.has(collectionPath(slug)), slug);
    }
  } else {
    for (const slug of ["synths", "bass", "spectral", "mix"] as const) {
      assert.equal(resolveCollection(slug), undefined, slug);
      assert.equal(isCollectionStocked(slug), false, slug);
      assert.ok(!sitemapPaths.has(collectionPath(slug)), slug);
    }
  }

  const jsonLd = collectionPageJsonLd({
    description: freeHub.description,
    name: freeHub.name,
    path: collectionPath(freeHub.slug),
    products: freeHub.products,
  });
  assert.equal(jsonLd["@type"], "CollectionPage");
  assert.equal(
    jsonLd.url,
    new URL(collectionPath(freeHub.slug), STUDIO.website).href
  );
});

// What each word tells a visitor they will find, and the plug-ins that are it.
const PROMISES: readonly (readonly [RegExp, readonly string[]])[] = [
  [/reverb/iu, ["lumenverb"]],
  [/resonator|dual/iu, ["diptych", "prism-vein"]],
  [/snare|claps|modal/iu, ["strike-body"]],
  [/cymbal|hi-hat/iu, ["hatflux"]],
  [/samplers|sample instrument|sample-map/iu, ["kindred", "kymogram"]],
  [/sequenc/iu, ["cutline"]],
  [/bass instrument|bass synth|reese/iu, ["subprint", "tract-form"]],
  [/synthesizers|pads and keys/iu, ["hba-2x9", "nitride", "torus-glide"]],
  [/mastering|multiband/iu, ["backplane", "peak-mantle"]],
  [/track separation/iu, ["phase-weld"]],
  [/ballistic|rhythm-to-pitch/iu, ["hitglide"]],
];

void test("hubs and the home page's guide name only kinds of plug-in the site lists", () => {
  const copy = [
    ...STOCKED_COLLECTIONS.map(
      ({ description, intro, name, slug, title }) =>
        [slug, [title, name, description, intro].join(" ")] as const
    ),
    ...LISTED_GUIDE.map(({ id, summary }) => [id, summary] as const),
  ];
  for (const [where, text] of copy) {
    for (const [word, slugs] of PROMISES) {
      assert.ok(
        !word.test(text) || slugs.some((slug) => isProductSlug(slug)),
        `${where} promises ${word.exec(text)?.[0]}, and the site lists none of ${slugs.join(", ")}: give it copy for the free plug-ins (whileFree, summaryWhileFree)`
      );
    }
  }
  for (const [word, slugs] of PROMISES) {
    for (const slug of slugs) {
      assert.ok(isReleasedSlug(slug), `${word}: unknown product ${slug}`);
    }
  }
});

void test("relatedProducts returns semantically related listed plugins and prefers same-shelf siblings", () => {
  for (const product of PRODUCTS) {
    const related = relatedProducts(product.slug, 4);
    assert.ok(related.length >= 1 && related.length <= 4, product.slug);
    const seen = new Set<string>();
    for (const entry of related) {
      assert.notEqual(entry.product.slug, product.slug);
      assert.ok(isProductSlug(entry.product.slug));
      assert.ok(!seen.has(entry.product.slug));
      seen.add(entry.product.slug);
      assert.ok(entry.reason.length > 0);
    }
  }
  if (PAID_PRODUCTS_LISTED) {
    const poleFieldRelated = relatedProducts("pole-field", 4).map(
      ({ product }) => product.slug
    );
    assert.ok(poleFieldRelated.slice(0, 2).includes("diptych"));
    assert.ok(poleFieldRelated.slice(0, 2).includes("prism-vein"));
  }
});

void test("pageMeta emits og:locale, Atom feed autodiscovery and article OpenGraph type, and next.config.ts canonicalizes www", async () => {
  const siteMeta = pageMeta("/plugins");
  assert.equal(siteMeta.openGraph?.locale, "en_US");
  assert.deepEqual(siteMeta.alternates?.types, {
    "application/atom+xml": [
      {
        title: `${STUDIO.publisher} releases`,
        url: `${STUDIO.repository}/releases.atom`,
      },
    ],
  });

  const articleMeta = pageMeta("/learn/pole-field", undefined, {
    publishedTime: FIELD_GUIDE_UPLOAD_DATE,
    type: "article",
  });
  assert.equal(
    articleMeta.openGraph !== null &&
      articleMeta.openGraph !== undefined &&
      "type" in articleMeta.openGraph
      ? articleMeta.openGraph.type
      : undefined,
    "article"
  );
  assert.equal(
    articleMeta.openGraph !== null &&
      articleMeta.openGraph !== undefined &&
      "publishedTime" in articleMeta.openGraph
      ? articleMeta.openGraph.publishedTime
      : undefined,
    FIELD_GUIDE_UPLOAD_DATE
  );

  const redirects = (await nextConfig.redirects?.()) ?? [];
  const apex = new URL(STUDIO.website).host;
  assert.ok(
    redirects.some(
      (rule) =>
        rule.permanent === true &&
        rule.source === "/:path*" &&
        rule.destination === `${STUDIO.website}/:path*` &&
        (rule.has?.some(
          (condition) =>
            condition.type === "host" && condition.value === `www.${apex}`
        ) ??
          false)
    ),
    "next.config.ts must permanently redirect www to apex"
  );
});
