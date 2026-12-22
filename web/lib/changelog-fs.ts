import { existsSync, readdirSync, readFileSync } from "node:fs";
import path from "node:path";

import type { ProductSlug } from "./catalog.ts";
import { PRODUCTS_BY_SLUG } from "./catalog.ts";
import type { ReleaseNoteEntry } from "./changelog.ts";
import { parseReleaseNote, RELEASE_NOTE_FILE } from "./changelog.ts";
import { compareVersionsDesc } from "./versions.ts";

// Resolves products/ whether invoked from web/ (next build, npm test) or the repository root.
// The fs calls below use turbopackIgnore so the bundler doesn't pull in the whole tree; the
// release notes reach the server through next.config.ts's outputFileTracingIncludes, because the
// changelog pages are revalidated and read them again at runtime. Without products/ the read
// throws, so a revalidation fails and the last good page stays served instead of an empty one.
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
  const fromRoot = path.resolve(
    /* turbopackIgnore: true */
    process.cwd(),
    "products"
  );
  if (
    !existsSync(
      /* turbopackIgnore: true */
      fromRoot
    )
  ) {
    throw new Error(
      "products/ is missing beside the site: next.config.ts must trace the release notes"
    );
  }
  return fromRoot;
};

// Reads every publishable release note in products/<slug>/docs/releases/*.md directly from the
// repository, newest first. Imported only by the changelog pages and tests.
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
