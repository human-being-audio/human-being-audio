import assert from "node:assert/strict";
import { readdirSync, readFileSync } from "node:fs";
import { test } from "node:test";
import { PRODUCTS } from "../lib/catalog.mjs";
import { pageMeta, pluginCard } from "../lib/metadata.mjs";

const app = new URL("../app/", import.meta.url);
const routeFiles = readdirSync(app, { recursive: true })
  .filter((file) => /(^|\/)(page\.jsx|layout\.tsx)$/.test(file))
  .map((file) => [file, readFileSync(new URL(file, app), "utf8")]);

test("every route's canonical path comes from pageMeta, so its og:url matches it", () => {
  assert.deepEqual(pageMeta("/learn").openGraph.url, pageMeta("/learn").alternates.canonical);
  for (const [file, source] of routeFiles) {
    assert.doesNotMatch(
      source,
      /alternates:\s*\{/,
      `app/${file} sets alternates itself: spread pageMeta(path) from lib/metadata.mjs instead, which also sets og:url`,
    );
    if (/export (const metadata|async function generateMetadata)/.test(source))
      assert.match(source, /pageMeta\(/, `app/${file} has metadata but no pageMeta(path): its og:url would be another page's`);
  }
});

test("every share image's alt says what that card shows, not the studio in general", () => {
  const images = readdirSync(app, { recursive: true }).filter((file) => /(^|\/)opengraph-image\.jsx$/.test(file));
  const alts = new Set(PRODUCTS.map((product) => pluginCard(product).alt));
  assert.equal(alts.size, PRODUCTS.length, "two plug-ins' share cards have the same alt");
  for (const product of PRODUCTS) assert.ok(pluginCard(product).alt.startsWith(`${product.name}, `));
  for (const file of images) {
    const alt = /export const alt = "([^"]+)"/.exec(readFileSync(new URL(file, app), "utf8"))?.[1];
    assert.ok(alt, `app/${file} exports no alt`);
    assert.ok(!alts.has(alt), `app/${file} repeats another share card's alt`);
    alts.add(alt);
  }
  for (const route of ["learn/", "learn/pole-field/"])
    assert.ok(images.includes(`${route}opengraph-image.jsx`), `app/${route} reuses a parent's share image: draw its own`);
  assert.ok(!images.some((file) => file.startsWith("plugins/")), "a plug-in's share card is app/plugins/[slug]/share-card.png, with pluginCard's alt");
  for (const file of ["plugins/[slug]/page.jsx", "plugins/[slug]/manual/page.jsx"])
    assert.match(readFileSync(new URL(file, app), "utf8"), /pageMeta\([^)]*\), pluginCard\(product\)\)/, `app/${file} shares no plug-in card`);
});
