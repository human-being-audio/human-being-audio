import { mkdirSync, writeFileSync } from "node:fs";
import path from "node:path";

import { isReleasedSlug, RELEASED_SLUGS } from "../lib/catalog.ts";
import { manualHtml } from "../lib/manual-html.ts";

// Writes the manual an installer carries for VERSION (factory/release/release.py manual). --newest writes it
// from these sources for an older VERSION, saying so instead of claiming to be that version's. Plain Node runs
// it: everything it imports is relative, a node: built-in or type-only, which tests/manual-html checks, so a
// release needs no npm install.
const USAGE =
  "usage: node web/scripts/manual.ts SLUG VERSION OUT.html [--newest]";
const VERSION = /^\d+\.\d+\.\d+$/u;

const [slug, version, out, ...options] = process.argv.slice(2);
if (
  slug === undefined ||
  version === undefined ||
  out === undefined ||
  options.some((option) => option !== "--newest")
) {
  throw new Error(USAGE);
}
if (!isReleasedSlug(slug)) {
  throw new Error(
    `${slug} is not a released product in studio.json; one of ${RELEASED_SLUGS.join(", ")}`
  );
}
if (!VERSION.test(version)) {
  throw new Error(`${version} is not a release version such as 1.2.0`);
}
mkdirSync(path.dirname(path.resolve(out)), { recursive: true });
writeFileSync(
  out,
  manualHtml(slug, { newest: options.includes("--newest"), version })
);
