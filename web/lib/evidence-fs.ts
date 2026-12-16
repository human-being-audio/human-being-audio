import { existsSync, readdirSync, readFileSync } from "node:fs";
import path from "node:path";

import { PRODUCT_SLUGS } from "./catalog.ts";
import type { ProductSlug } from "./catalog.ts";
import { SHARED_CREDITS } from "./credits.ts";
import type { Evidence, TestCounts } from "./evidence.ts";
import {
  countTests,
  includesHeader,
  parseClapValidator,
  parsePluginval,
  testMacros,
} from "./evidence.ts";

// Read once when /how-we-build is built (from web/ or the repository root, as lib/changelog-fs.ts
// is), so the page states what the repository holds at that commit.
export const repoRoot = (): string => {
  for (const candidate of [
    path.resolve(
      /* turbopackIgnore: true */
      process.cwd(),
      ".."
    ),
    process.cwd(),
  ]) {
    if (
      existsSync(
        /* turbopackIgnore: true */
        path.join(candidate, "studio.json")
      )
    ) {
      return candidate;
    }
  }
  throw new Error(
    "studio.json is missing above the site: build it from the repository"
  );
};

export const readRepoFile = (relative: string): string =>
  readFileSync(
    path.join(
      /* turbopackIgnore: true */
      repoRoot(),
      relative
    ),
    "utf-8"
  );

const SOURCE = /\.(?:c|cc|cpp|h|hpp|mm)$/u;
// A local build tree holds fetched dependencies' sources and tests, which are not the plug-in's.
const SKIPPED = /^(?:build|\.|node_modules$)/u;

const walk = (dir: string, keep: (file: string) => boolean): string[] => {
  if (
    !existsSync(
      /* turbopackIgnore: true */
      dir
    )
  ) {
    return [];
  }
  return readdirSync(
    /* turbopackIgnore: true */
    dir,
    { withFileTypes: true }
  ).flatMap((entry) => {
    if (SKIPPED.test(entry.name)) {
      return [];
    }
    const full = path.join(dir, entry.name);
    if (entry.isDirectory()) {
      return walk(full, keep);
    }
    return keep(full) ? [full] : [];
  });
};

const read = (file: string): string =>
  readFileSync(
    /* turbopackIgnore: true */
    file,
    "utf-8"
  );

const productTests = (
  root: string,
  slug: ProductSlug,
  macros: ReadonlyMap<string, number>
): TestCounts => {
  const tests = path.join(root, "products", slug, "tests");
  const scripts = walk(path.join(tests, "ui", "scripts"), () => true).length;
  return countTests(
    walk(tests, (file) => SOURCE.test(file)).map((file) => ({
      file,
      text: read(file),
    })),
    scripts,
    macros
  );
};

// The plug-in's own sources, its tests left out.
const productSources = (root: string, slug: ProductSlug): string[] =>
  walk(path.join(root, "products", slug), (file) => SOURCE.test(file))
    .filter((file) => !file.includes(`${path.sep}tests${path.sep}`))
    .map(read);

// What the site says of the plug-ins it lists, or of `slugs`.
export const readEvidence = (
  slugs: readonly ProductSlug[] = PRODUCT_SLUGS
): Evidence => {
  const root = repoRoot();
  const sources = new Map(
    slugs.map((slug) => [slug, productSources(root, slug)])
  );
  const headerUsers: Record<string, ProductSlug[]> = {};
  for (const { header } of SHARED_CREDITS) {
    headerUsers[header] = slugs.filter((slug) =>
      (sources.get(slug) ?? []).some((source) => includesHeader(source, header))
    );
  }
  const modules = walk(path.join(root, "modules"), (file) => SOURCE.test(file));
  const shared = modules.filter((file) =>
    file.includes(`${path.sep}tests${path.sep}`)
  );
  // The test macros the products share (HBA_PARAMETER_REFERENCE_TESTS and the like).
  const macros = testMacros(
    modules
      .filter((file) => file.includes(`${path.sep}testing${path.sep}`))
      .map(read)
  );
  return {
    clapValidator: parseClapValidator(
      readRepoFile("factory/release/clap-validator.sh")
    ),
    headerUsers,
    pluginval: parsePluginval(readRepoFile("factory/release/pluginval.sh")),
    products: new Map(
      slugs.map((slug) => [slug, productTests(root, slug, macros)])
    ),
    sharedTests: countTests(
      shared.map((file) => ({ file, text: read(file) })),
      0,
      macros
    ).cases,
  };
};
