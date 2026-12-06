import assert from "node:assert/strict";
import { readFileSync, readdirSync } from "node:fs";
import { test } from "node:test";
import { FIELD_GUIDE_CHAPTERS, PRODUCTS_BY_SLUG, PRODUCT_SLUGS } from "../lib/catalog.mjs";
import { pluginPath } from "../lib/structuredData.mjs";

// The Field Guide quotes C++ from the repository with a file and line range (CodeExcerpt links to GitHub at those
// lines). Each excerpt's first line must still be the source line its range starts at, so edits that move the code
// fail here instead of silently linking to the wrong lines.

const repo = new URL("../../", import.meta.url);
const components = new URL("../app/learn/pole-field/components/", import.meta.url);

const read = (url) => readFileSync(url, "utf8");
const normalise = (line) => {
  const trimmed = line.trim();
  const code = trimmed.startsWith("//") ? trimmed : trimmed.split("//")[0];
  return code.replace(/\s+/g, " ").trim();
};

const excerpts = new Map(
  [...read(new URL("GuidePrimitives.jsx", components)).matchAll(/export const (CPP_\w+) = `([\s\S]*?)`;/g)].map(
    ([, name, body]) => [name, body.split("\n")],
  ),
);

const quotes = readdirSync(components)
  .filter((name) => name.endsWith(".jsx"))
  .flatMap((name) =>
    [...read(new URL(name, components)).matchAll(/file="([^"]+)"\s*lines="(\d+)-(\d+)"\s*code=\{(CPP_\w+)\}/g)].map(
      ([, file, first, last, code]) => ({ lab: name, file, first: Number(first), last: Number(last), code }),
    ),
  );

test("every Field Guide lab quotes a C++ excerpt", () => {
  assert.ok(quotes.length >= 5, `found ${quotes.length} quoted excerpts`);
});

for (const quote of quotes) {
  test(`${quote.lab} quotes ${quote.file}:${quote.first}-${quote.last} where the code lives`, () => {
    const lines = excerpts.get(quote.code);
    assert.ok(lines, `${quote.code} is not defined in GuidePrimitives.jsx`);
    const [header, anchor] = lines;
    assert.ok(header.startsWith(`// ${quote.file}`), `${quote.code} header names another file: ${header}`);
    const headerRange = /:(\d+)-(\d+)/.exec(header);
    if (headerRange)
      assert.equal(Number(headerRange[1]), quote.first, `${quote.code} header and ${quote.lab} disagree on the start`);

    const source = read(new URL(quote.file, repo)).split("\n");
    assert.ok(quote.last <= source.length, `${quote.file} has only ${source.length} lines`);
    assert.equal(normalise(source[quote.first - 1]), normalise(anchor), `${quote.file}:${quote.first} moved`);
  });
}

function jsxFiles(dir) {
  const out = [];
  for (const entry of readdirSync(dir, { withFileTypes: true })) {
    const url = new URL(entry.isDirectory() ? `${entry.name}/` : entry.name, dir);
    if (entry.isDirectory()) out.push(...jsxFiles(url));
    else if (/\.(jsx|tsx)$/.test(entry.name)) out.push(url);
  }
  return out;
}

test("every live Field Guide's download link opens its plug-in page at a real section", () => {
  const learnDir = new URL("../app/learn/", import.meta.url);
  const pluginPage = read(new URL("../app/plugins/[slug]/page.jsx", import.meta.url));
  const pluginIds = new Set([...pluginPage.matchAll(/\bid="([^"]+)"/g)].map(([, id]) => id));
  const homeCardSlugs = new Set(PRODUCT_SLUGS);

  for (const file of jsxFiles(learnDir)) {
    const source = read(file);
    for (const [, target] of source.matchAll(/href="\/#([a-z0-9-]+)"/g)) {
      assert.ok(
        !homeCardSlugs.has(target),
        `${file.pathname} links to home-page card /#${target} instead of ${pluginPath(target)}#offer`,
      );
    }
  }

  const liveProductGuides = FIELD_GUIDE_CHAPTERS.filter((ch) => ch.live && ch.slug in PRODUCTS_BY_SLUG);
  assert.ok(liveProductGuides.length >= 1, "expected at least one live product Field Guide");

  for (const chapter of liveProductGuides) {
    const dir = new URL(`${chapter.slug}/`, learnDir);
    const expectedBase = pluginPath(chapter.slug);
    const downloadHrefs = [];
    for (const file of jsxFiles(dir)) {
      const source = read(file);
      for (const [tag] of source.matchAll(/<Link\b[^>]*>/g)) {
        const classMatch = /\bclassName="([^"]*)"/.exec(tag);
        const hrefMatch = /\bhref="([^"]*)"/.exec(tag);
        if (!classMatch || !hrefMatch) continue;
        const classes = classMatch[1].split(/\s+/);
        if (classes.includes("fg-cta__btn") && !classes.includes("fg-cta__btn--ghost")) {
          downloadHrefs.push(hrefMatch[1]);
        }
      }
    }
    assert.ok(downloadHrefs.length >= 1, `${chapter.slug} guide has no primary download CTA link`);
    for (const href of downloadHrefs) {
      const [path, fragment] = href.split("#");
      assert.equal(path, expectedBase, `${chapter.slug} download CTA must point to ${expectedBase}, got ${href}`);
      if (fragment) {
        assert.ok(pluginIds.has(fragment), `${chapter.slug} download CTA targets missing fragment #${fragment}`);
      }
    }
  }
});
