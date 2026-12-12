import assert from "node:assert/strict";
import { readdirSync, readFileSync } from "node:fs";
import path from "node:path";
import { test } from "node:test";

import { PRODUCTS, PRODUCTS_BY_SLUG } from "../lib/catalog.ts";
import { lessons } from "../lib/lessons.ts";
import { lessonCard, pageMeta, pluginCard } from "../lib/metadata.ts";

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
  const learnMeta = pageMeta("/learn");
  assert.deepEqual(learnMeta.openGraph?.url, learnMeta.alternates?.canonical);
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

void test("every share image's alt says what that card shows, not the studio in general", () => {
  const images = readdirSync(app, { encoding: "utf-8", recursive: true })
    .map((file) => file.split(path.sep).join("/"))
    .filter((file) => OG_IMAGE_PATTERN.test(file));
  const alts = new Set(PRODUCTS.map((product) => pluginCard(product).alt));
  assert.equal(
    alts.size,
    PRODUCTS.length,
    "two plug-ins' share cards have the same alt"
  );
  for (const product of PRODUCTS) {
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
    assert.equal(card.url, `/learn/${slug}/poster.webp`);
    assert.match(
      readFileSync(new URL(`../public${card.url}`, import.meta.url)).toString(
        "ascii",
        8,
        12
      ),
      /^WEBP$/u
    );
    assert.ok(card.alt.includes(title));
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
      /pageMeta\([\s\S]*?pluginCard\(product\)\)/u,
      `app/${file} shares no plug-in card`
    );
  }
});
