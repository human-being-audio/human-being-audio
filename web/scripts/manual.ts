import { mkdirSync, writeFileSync } from "node:fs";
import path from "node:path";

import { isProductSlug, PRODUCT_SLUGS } from "../lib/catalog.ts";
import { manualHtml } from "../lib/manual-html.ts";

// Writes the manual a release packages in place of a read-me (factory/release/release.py `manual`). Plain
// Node runs it: everything it imports is relative, a node: built-in or type-only, which tests/manual-html
// checks, so a release needs no npm install.
const USAGE = "usage: node web/scripts/manual.ts SLUG VERSION OUT.html";
const VERSION = /^\d+\.\d+\.\d+$/u;

const [slug, version, out] = process.argv.slice(2);
if (slug === undefined || version === undefined || out === undefined) {
  throw new Error(USAGE);
}
if (!isProductSlug(slug)) {
  throw new Error(
    `${slug} is not in studio.json; one of ${PRODUCT_SLUGS.join(", ")}`
  );
}
if (!VERSION.test(version)) {
  throw new Error(`${version} is not a release version such as 1.2.0`);
}
mkdirSync(path.dirname(path.resolve(out)), { recursive: true });
writeFileSync(out, manualHtml(slug, version));
