import assert from "node:assert/strict";
import { readdirSync, readFileSync } from "node:fs";
import { test } from "node:test";

import {
  FIELD_GUIDE_CHAPTERS,
  isProductSlug,
  PRODUCT_SLUGS,
  PRODUCTS_BY_SLUG,
} from "../lib/catalog.ts";
import { pluginPath } from "../lib/structured-data.ts";

// The Field Guide quotes C++ from the repository with a file and line range (CodeExcerpt links to GitHub at those
// lines). Each excerpt's first line must still be the source line its range starts at, so edits that move the code
// fail here instead of silently linking to the wrong lines.

const repo = new URL("../../", import.meta.url);
const components = new URL(
  "../app/learn/pole-field/components/",
  import.meta.url
);

const read = (url: URL): string => readFileSync(url, "utf-8");

const normalise = (line: string): string => {
  const trimmed = line.trim();
  const code = trimmed.startsWith("//")
    ? trimmed
    : (trimmed.split("//")[0] ?? "");
  return code.replaceAll(/\s+/gu, " ").trim();
};

const EXCERPT_PATTERN =
  /export const (?<name>CPP_\w+)\s*=\s*`(?<body>[\s\S]*?)`;/gu;
const CODE_EXCERPT_TAG_PATTERN = /<CodeExcerpt\b[\s\S]*?\/>/gu;
const ATTR_FILE_PATTERN = /\bfile="(?<file>[^"]+)"/u;
const ATTR_LINES_PATTERN = /\blines="(?<first>\d+)-(?<last>\d+)"/u;
const ATTR_CODE_PATTERN = /\bcode=\{(?<code>CPP_\w+)\}/u;
const HEADER_RANGE_PATTERN = /:(?<first>\d+)-(?<last>\d+)/u;
const JSX_EXT_PATTERN = /\.(?:jsx|tsx)$/u;
const ID_ATTR_PATTERN = /\bid="(?<id>[^"]+)"/gu;
const HOME_CARD_HREF_PATTERN = /href="\/#(?<target>[a-z0-9-]+)"/gu;
const LINK_TAG_PATTERN = /<Link\b[^>]*>/gu;
const CLASS_NAME_PATTERN = /\bclassName="(?<className>[^"]*)"/u;
const HREF_PATTERN = /\bhref="(?<href>[^"]*)"/u;

const excerpts = new Map<string, string[]>(
  [
    ...read(new URL("guide-primitives.tsx", components)).matchAll(
      EXCERPT_PATTERN
    ),
  ]
    .map((match): [string, string[]] | null => {
      const name = match.groups?.name;
      const body = match.groups?.body;
      return name !== undefined && body !== undefined
        ? [name, body.split("\n")]
        : null;
    })
    .filter((entry): entry is [string, string[]] => entry !== null)
);

interface CodeQuote {
  lab: string;
  file: string;
  first: number;
  last: number;
  code: string;
}

const quotes: CodeQuote[] = readdirSync(components)
  .filter((name) => name.endsWith(".tsx"))
  .flatMap((name) =>
    [...read(new URL(name, components)).matchAll(CODE_EXCERPT_TAG_PATTERN)]
      .map(([tag]): CodeQuote | null => {
        const file = ATTR_FILE_PATTERN.exec(tag)?.groups?.file;
        const linesMatch = ATTR_LINES_PATTERN.exec(tag);
        const code = ATTR_CODE_PATTERN.exec(tag)?.groups?.code;
        const first = linesMatch?.groups?.first;
        const last = linesMatch?.groups?.last;
        if (
          file === undefined ||
          first === undefined ||
          last === undefined ||
          code === undefined
        ) {
          return null;
        }
        return {
          code,
          file,
          first: Number(first),
          lab: name,
          last: Number(last),
        };
      })
      .filter((entry): entry is CodeQuote => entry !== null)
  );

void test("every Field Guide lab quotes a C++ excerpt", () => {
  assert.ok(quotes.length >= 5, `found ${quotes.length} quoted excerpts`);
});

for (const quote of quotes) {
  void test(`${quote.lab} quotes ${quote.file}:${quote.first}-${quote.last} where the code lives`, () => {
    const lines = excerpts.get(quote.code);
    assert.ok(
      lines !== undefined,
      `${quote.code} is not defined in guide-primitives.tsx`
    );
    const [header = "", anchor = ""] = lines;
    assert.ok(
      header.startsWith(`// ${quote.file}`),
      `${quote.code} header names another file: ${header}`
    );
    const headerRange = HEADER_RANGE_PATTERN.exec(header);
    if (headerRange?.groups?.first !== undefined) {
      assert.equal(
        Number(headerRange.groups.first),
        quote.first,
        `${quote.code} header and ${quote.lab} disagree on the start`
      );
    }

    const source = read(new URL(quote.file, repo)).split("\n");
    assert.ok(
      quote.last <= source.length,
      `${quote.file} has only ${source.length} lines`
    );
    const sourceLine = source[quote.first - 1];
    assert.ok(sourceLine !== undefined);
    assert.equal(
      normalise(sourceLine),
      normalise(anchor),
      `${quote.file}:${quote.first} moved`
    );
  });
}

// A range quoted inside an excerpt, "(engine/src/pole_zero.h:87-89):", names the lines that follow it, by a path in
// the excerpt's own product. Each of them must still be the source line it names.
const INLINE_RANGE_PATTERN =
  /\((?<file>[\w./-]+\.(?:h|cpp)):(?<first>\d+)-(?<last>\d+)\):?$/u;
const HEADER_FILE_PATTERN = /^\/\/ (?<file>\S+)/u;

void test("a line range quoted inside an excerpt is the source at those lines", () => {
  let checked = 0;
  for (const [name, lines] of excerpts) {
    const headerFile = HEADER_FILE_PATTERN.exec(lines[0] ?? "")?.groups?.file;
    if (headerFile === undefined) {
      continue;
    }
    const product = headerFile.split("/").slice(0, 2).join("/");
    for (const [at, line] of lines.entries()) {
      const range = INLINE_RANGE_PATTERN.exec(line.trim())?.groups;
      if (range?.file === undefined) {
        continue;
      }
      const source = read(new URL(`${product}/${range.file}`, repo)).split(
        "\n"
      );
      const first = Number(range.first);
      const last = Number(range.last);
      for (let n = first; n <= last; n += 1) {
        assert.equal(
          normalise(lines[at + 1 + n - first] ?? ""),
          normalise(source[n - 1] ?? ""),
          `${name} quotes ${product}/${range.file}:${n}, which moved`
        );
      }
      checked += 1;
    }
  }
  assert.ok(checked >= 1, "no line range quoted inside an excerpt was found");
});

const jsxFiles = (dir: URL): URL[] => {
  const out: URL[] = [];
  for (const entry of readdirSync(dir, { withFileTypes: true })) {
    const url = new URL(
      entry.isDirectory() ? `${entry.name}/` : entry.name,
      dir
    );
    if (entry.isDirectory()) {
      out.push(...jsxFiles(url));
    } else if (JSX_EXT_PATTERN.test(entry.name)) {
      out.push(url);
    }
  }
  return out;
};

void test("every live Field Guide's download link opens its plug-in page at a real section", () => {
  const learnDir = new URL("../app/learn/", import.meta.url);
  const pluginPage = read(
    new URL("../app/plugins/[slug]/page.tsx", import.meta.url)
  );
  const pluginIds = new Set(
    [...pluginPage.matchAll(ID_ATTR_PATTERN)]
      .map((match) => match.groups?.id)
      .filter((id): id is string => id !== undefined)
  );
  const homeCardSlugs = new Set<string>(PRODUCT_SLUGS);

  for (const file of jsxFiles(learnDir)) {
    const source = read(file);
    for (const match of source.matchAll(HOME_CARD_HREF_PATTERN)) {
      const target = match.groups?.target;
      if (target !== undefined) {
        assert.ok(
          !homeCardSlugs.has(target),
          `${file.pathname} links to home-page card /#${target} instead of ${pluginPath(target)}#offer`
        );
      }
    }
  }

  const liveProductGuides = FIELD_GUIDE_CHAPTERS.filter(
    (chapter) =>
      chapter.live &&
      isProductSlug(chapter.slug) &&
      Object.hasOwn(PRODUCTS_BY_SLUG, chapter.slug)
  );
  assert.ok(
    liveProductGuides.length >= 1,
    "expected at least one live product Field Guide"
  );

  for (const chapter of liveProductGuides) {
    const dir = new URL(`${chapter.slug}/`, learnDir);
    const expectedBase = pluginPath(chapter.slug);
    const downloadHrefs: string[] = [];
    for (const file of jsxFiles(dir)) {
      const source = read(file);
      for (const [tag] of source.matchAll(LINK_TAG_PATTERN)) {
        const className = CLASS_NAME_PATTERN.exec(tag)?.groups?.className;
        const href = HREF_PATTERN.exec(tag)?.groups?.href;
        if (className === undefined || href === undefined) {
          continue;
        }
        const classes = className.split(/\s+/u);
        if (
          classes.includes("fg-cta__btn") &&
          !classes.includes("fg-cta__btn--ghost")
        ) {
          downloadHrefs.push(href);
        }
      }
    }
    assert.ok(
      downloadHrefs.length >= 1,
      `${chapter.slug} guide has no primary download CTA link`
    );
    for (const href of downloadHrefs) {
      const [pagePath, fragment] = href.split("#");
      assert.equal(
        pagePath,
        expectedBase,
        `${chapter.slug} download CTA must point to ${expectedBase}, got ${href}`
      );
      if (fragment !== undefined && fragment.length > 0) {
        assert.ok(
          pluginIds.has(fragment),
          `${chapter.slug} download CTA targets missing fragment #${fragment}`
        );
      }
    }
  }
});
