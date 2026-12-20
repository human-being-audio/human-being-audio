import assert from "node:assert/strict";
import { readdirSync, readFileSync } from "node:fs";
import path from "node:path";
import { test } from "node:test";

import manifest from "../app/manifest.ts";
import { course } from "../lib/blind-corner.ts";
import { RELEASED_PRODUCTS, PRODUCTS_BY_SLUG } from "../lib/catalog.ts";
import { guidesDescription, lessons } from "../lib/lessons.ts";
import { manualDocument } from "../lib/manual-document.ts";
import {
  courseCard,
  lessonCard,
  MAX_DESCRIPTION_LENGTH,
  MAX_TITLE_LENGTH,
  pageMeta,
  pluginCard,
  pluginsPageDescription,
  productPageDescription,
  productPageTitle,
  ROOT_SHARE_IMAGE,
  rootShareCard,
  SHARE_SIZE,
  SITE_DESCRIPTION,
  SITE_TITLE,
  siteDescription,
  TITLE_SUFFIX,
} from "../lib/metadata.ts";
import { lessonPath } from "../lib/structured-data.ts";

const app = new URL("../app/", import.meta.url);
const ROUTE_FILE_PATTERN = /(?:^|\/)(?:page\.tsx|layout\.tsx)$/u;
const OG_IMAGE_PATTERN = /(?:^|\/)opengraph-image\.tsx$/u;
const METADATA_EXPORT_PATTERN =
  /export const (?:metadata|generateMetadata)\b|export async function generateMetadata\b/u;
const ALT_EXPORT_PATTERN = /export const alt\s*=\s*"(?<alt>[^"]+)"/u;

const routeFiles = readdirSync(app, { encoding: "utf-8", recursive: true })
  .map((file) => file.split(path.sep).join("/"))
  .filter((file) => ROUTE_FILE_PATTERN.test(file))
  .map((file): readonly [string, string] => [
    file,
    readFileSync(new URL(file, app), "utf-8"),
  ]);

void test("every route's canonical path comes from pageMeta, so its og:url matches it", () => {
  const learnMeta = pageMeta("/learn", null);
  assert.deepEqual(learnMeta.openGraph?.url, learnMeta.alternates?.canonical);
  assert.equal(learnMeta.openGraph?.images, undefined);

  const aboutMeta = pageMeta("/about");
  assert.deepEqual(aboutMeta.openGraph?.images, [ROOT_SHARE_IMAGE]);
  assert.deepEqual(aboutMeta.twitter, {
    card: "summary_large_image",
    images: [{ alt: ROOT_SHARE_IMAGE.alt, url: ROOT_SHARE_IMAGE.url }],
  });

  for (const [file, source] of routeFiles) {
    assert.doesNotMatch(
      source,
      /alternates:\s*\{/u,
      `app/${file} sets alternates itself: spread pageMeta(path) from lib/metadata.ts instead, which also sets og:url`
    );
    if (METADATA_EXPORT_PATTERN.test(source)) {
      assert.match(
        source,
        /pageMeta\(/u,
        `app/${file} has metadata but no pageMeta(path): its og:url would be another page's`
      );
    }
  }
});

void test("favicon.ico, apple-icon.png and web manifest exist with valid formats", () => {
  const ico = readFileSync(new URL("favicon.ico", app));
  assert.deepEqual(ico.subarray(0, 4), Buffer.from([0x00, 0x00, 0x01, 0x00]));
  assert.ok(
    ico.readUInt16LE(4) >= 2,
    "favicon.ico should carry multiple sizes"
  );

  const apple = readFileSync(new URL("apple-icon.png", app));
  assert.deepEqual(apple.subarray(0, 4), Buffer.from([0x89, 0x50, 0x4e, 0x47]));

  const data = manifest();
  assert.equal(data.start_url, "/");
  assert.ok(Array.isArray(data.icons) && data.icons.length >= 2);
});

const assertSnippetBudgets = (
  route: string,
  title: string,
  description: string
) => {
  const rendered = title.includes("Human Being Audio")
    ? title
    : `${title}${TITLE_SUFFIX}`;
  assert.ok(
    rendered.length > 0 && rendered.length <= MAX_TITLE_LENGTH,
    `${route}: title is ${rendered.length} chars (max ${MAX_TITLE_LENGTH}): "${rendered}"`
  );
  assert.ok(
    description.length > 0 && description.length <= MAX_DESCRIPTION_LENGTH,
    `${route}: description is ${description.length} chars (max ${MAX_DESCRIPTION_LENGTH}): "${description}"`
  );
};

void test("every indexable page stays within 60-character titles and 160-character descriptions", () => {
  assertSnippetBudgets("/", SITE_TITLE, SITE_DESCRIPTION);
  for (const paidListed of [false, true]) {
    assertSnippetBudgets(
      `/ (paidListed=${String(paidListed)})`,
      SITE_TITLE,
      siteDescription(paidListed)
    );
    assertSnippetBudgets(
      `/plugins (paidListed=${String(paidListed)})`,
      "Plugins",
      pluginsPageDescription(paidListed)
    );
  }
  assert.match(siteDescription(false), /\bfree\b/iu);
  assert.match(pluginsPageDescription(false), /\bfree\b/iu);

  const manualDescriptions = new Set<string>();
  for (const product of RELEASED_PRODUCTS) {
    const title = productPageTitle(product);
    const description = productPageDescription(product);
    assertSnippetBudgets(`/plugins/${product.slug}`, title, description);
    assert.match(
      title,
      / · \S/u,
      `${product.slug}: productPageTitle dropped its category descriptor ("${title}") — add a SHORT_KIND entry`
    );
    if (product.tier === "free") {
      assert.match(
        title,
        /\bFree\b/u,
        `${product.slug}: free plugin title should surface "Free" ("${title}")`
      );
    }
    for (const os of ["macOS", "Windows", "Linux"]) {
      assert.ok(
        description.includes(os),
        `${product.slug}: productPageDescription omitted ${os} ("${description}")`
      );
    }
    const manual = manualDocument(product.slug);
    assertSnippetBudgets(
      `/plugins/${product.slug}/manual`,
      manual.title,
      manual.description
    );
    assert.ok(
      manual.description.includes(product.name),
      `${product.slug}: manual description should name ${product.name}`
    );
    if (product.slug === "afterbar") {
      assert.doesNotMatch(manual.description, /parameter ranges/iu);
    }
    manualDescriptions.add(manual.description);
    assertSnippetBudgets(
      `/plugins/${product.slug}/changelog`,
      `${product.name} version history`,
      `Full version history and release notes for ${product.name} through 9.9.9, rendered directly from the repository release notes.`
    );
  }
  assert.equal(
    manualDescriptions.size,
    RELEASED_PRODUCTS.length,
    "every product manual should have a tailored, unique description"
  );
});

void test("Field Guides, Blind Corner chapters and static pages stay within snippet budgets", () => {
  for (const lesson of lessons) {
    const product = PRODUCTS_BY_SLUG[lesson.slug];
    assertSnippetBudgets(
      lessonPath(lesson.slug),
      `${lesson.title} · ${product.name}`,
      lesson.seoDescription
    );
    assert.ok(
      lesson.seoDescription.length >= 120,
      `${lesson.slug}: lesson seoDescription is too short (${lesson.seoDescription.length} chars)`
    );
  }
  for (const chapter of course) {
    assertSnippetBudgets(
      `/learn/blind-corner/${chapter.slug}`,
      `${chapter.title} · Blind Corner`,
      chapter.seoDescription
    );
    assert.ok(
      chapter.seoDescription.length >= 120,
      `${chapter.slug}: chapter seoDescription is too short (${chapter.seoDescription.length} chars)`
    );
  }

  const staticPages = [
    "about/page.tsx",
    "faq/page.tsx",
    "support/page.tsx",
    "press/page.tsx",
    "privacy/page.tsx",
    "terms/page.tsx",
    "how-we-build/page.tsx",
  ];
  for (let listed = 1; listed <= lessons.length; listed += 1) {
    for (const chapters of [0, course.length]) {
      assertSnippetBudgets(
        `/learn with ${listed} guides and ${chapters} chapters`,
        "Field Guides",
        guidesDescription(listed, chapters)
      );
    }
  }
  for (const file of staticPages) {
    const source = readFileSync(new URL(file, app), "utf-8");
    const titleMatch = /\btitle:\s*(?:"(?<dq>[^"]+)"|`(?<bt>[^`]+)`)/u.exec(
      source
    );
    const descMatch =
      /\bdescription:\s*(?:\n\s*)?(?:"(?<dq>[^"]+)"|`(?<bt>[^`]+)`)/u.exec(
        source
      );
    const title = (
      titleMatch?.groups?.dq ??
      titleMatch?.groups?.bt ??
      ""
    ).trim();
    const description = (descMatch?.groups?.dq ?? descMatch?.groups?.bt ?? "")
      .replaceAll(/\$\{[^}]+\}/gu, "30")
      .trim();
    assertSnippetBudgets(`/${file}`, title, description);
  }
});

void test("every share image's alt says what that card shows, not the studio in general", () => {
  const images = readdirSync(app, { encoding: "utf-8", recursive: true })
    .map((file) => file.split(path.sep).join("/"))
    .filter((file) => OG_IMAGE_PATTERN.test(file));
  const alts = new Set(
    RELEASED_PRODUCTS.map((product) => pluginCard(product).alt)
  );
  assert.equal(
    alts.size,
    RELEASED_PRODUCTS.length,
    "two plug-ins' share cards have the same alt"
  );
  for (const product of RELEASED_PRODUCTS) {
    assert.ok(pluginCard(product).alt.startsWith(`${product.name}, `));
  }
  for (const file of images) {
    const alt = ALT_EXPORT_PATTERN.exec(
      readFileSync(new URL(file, app), "utf-8")
    )?.groups?.alt;
    assert.ok(
      alt !== undefined && alt.length > 0,
      `app/${file} exports no alt`
    );
    assert.ok(!alts.has(alt), `app/${file} repeats another share card's alt`);
    alts.add(alt);
  }
  assert.ok(images.includes("learn/opengraph-image.tsx"));
  for (const { slug, title } of lessons) {
    const card = lessonCard(PRODUCTS_BY_SLUG[slug], title);
    assert.equal(card.url, `${lessonPath(slug)}/share-card.png`);
    assert.equal(card.type, "image/png");
    assert.equal(card.width, SHARE_SIZE.width);
    assert.equal(card.height, SHARE_SIZE.height);
    assert.ok(card.alt.includes(title));
    assert.ok(!alts.has(card.alt));
    alts.add(card.alt);
  }
  for (const chapter of course) {
    const card = courseCard(chapter);
    assert.equal(
      card.url,
      `/learn/blind-corner/${chapter.slug}/share-card.png`
    );
    assert.equal(card.type, "image/png");
    assert.equal(card.width, SHARE_SIZE.width);
    assert.equal(card.height, SHARE_SIZE.height);
    assert.ok(card.alt.includes(chapter.title));
    assert.ok(!alts.has(card.alt));
    alts.add(card.alt);
  }
  assert.ok(
    !images.some((file) => file.startsWith("plugins/")),
    "a plug-in's share card is app/plugins/[slug]/share-card.png, with pluginCard's alt"
  );
  for (const file of [
    "plugins/[slug]/page.tsx",
    "plugins/[slug]/manual/page.tsx",
    "plugins/[slug]/changelog/page.tsx",
  ]) {
    assert.match(
      readFileSync(new URL(file, app), "utf-8"),
      /pageMeta\([\s\S]*?pluginCard\(product\)[,)]/u,
      `app/${file} shares no plug-in card`
    );
  }
});

void test("root share card copy adapts to free-only vs paid-listed storefronts, and 404 drops og:url", () => {
  const freeOnly = RELEASED_PRODUCTS.filter((p) => p.tier === "free");
  const freeCard = rootShareCard(freeOnly, false);
  assert.equal(freeCard.kicker, `${freeOnly.length} free plugins`);
  assert.equal(freeCard.tag, "Free");
  assert.doesNotMatch(freeCard.tag, /\$/u);
  assert.doesNotMatch(freeCard.line, /drum machine/iu);

  const paidCard = rootShareCard(RELEASED_PRODUCTS, true);
  assert.equal(
    paidCard.kicker,
    `${RELEASED_PRODUCTS.length} plugins · ${freeOnly.length} free`
  );
  assert.match(paidCard.tag, /^All for \$\d+$/u);

  const notFoundSource = readFileSync(new URL("not-found.tsx", app), "utf-8");
  assert.match(notFoundSource, /openGraph:\s*\{/u);
  assert.doesNotMatch(notFoundSource, /\burl:\s*["']\//u);
});
