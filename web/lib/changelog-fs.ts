import { existsSync, readdirSync, readFileSync } from "node:fs";
import path from "node:path";

import type { ProductSlug } from "./catalog.ts";
import { PRODUCTS_BY_SLUG } from "./catalog.ts";
import type { ReleaseNoteEntry } from "./changelog.ts";
import {
  compareVersionsDesc,
  parseReleaseNote,
  RELEASE_NOTE_FILE,
} from "./changelog.ts";

// Resolves products/ whether invoked from web/ (next build, npm test) or the repository root.
// Every fs call below uses turbopackIgnore because changelog pages are force-static SSG
// (read only at build time, never in serverless runtime bundles).
const productsRoot = (): string => {
  const fromWeb = path.resolve(
    /* turbopackIgnore: true */
    process.cwd(),
    "..",
    "products"
  );
  if (
    existsSync(
      /* turbopackIgnore: true */
      fromWeb
    )
  ) {
    return fromWeb;
  }
  return path.resolve(
    /* turbopackIgnore: true */
    process.cwd(),
    "products"
  );
};

// Reads every publishable release note in products/<slug>/docs/releases/*.md directly from the
// repository, newest first. Imported only by force-static changelog pages and unit tests.
export const readProductChangelog = (slug: ProductSlug): ReleaseNoteEntry[] => {
  const dir = path.join(
    /* turbopackIgnore: true */
    productsRoot(),
    slug,
    "docs",
    "releases"
  );
  if (
    !existsSync(
      /* turbopackIgnore: true */
      dir
    )
  ) {
    return [];
  }
  const fallbackName = PRODUCTS_BY_SLUG[slug].name;
  const entries: ReleaseNoteEntry[] = [];
  const filenames = readdirSync(
    /* turbopackIgnore: true */
    dir
  );
  for (const filename of filenames) {
    const version = RELEASE_NOTE_FILE.exec(filename)?.groups?.version;
    if (version !== undefined) {
      const filePath = path.join(
        /* turbopackIgnore: true */
        dir,
        filename
      );
      const raw = readFileSync(
        /* turbopackIgnore: true */
        filePath,
        "utf-8"
      );
      entries.push(parseReleaseNote(slug, version, raw, fallbackName));
    }
  }
  return entries.toSorted((left, right) =>
    compareVersionsDesc(left.version, right.version)
  );
};
