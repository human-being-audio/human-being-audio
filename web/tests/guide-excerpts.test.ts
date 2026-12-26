import assert from "node:assert/strict";
import { readdirSync, readFileSync } from "node:fs";
import { test } from "node:test";

import { PRODUCT_SLUGS, STUDIO } from "../lib/catalog.ts";
import { readRepoFile } from "../lib/evidence-fs.ts";
import { POLE_FIELD_EXCERPTS } from "../lib/pole-field-excerpts.ts";
import { readPoleFieldExcerpts } from "../lib/source-quotes-fs.ts";
import { locateQuote, sourceHref } from "../lib/source-quotes.ts";
import { pluginPath } from "../lib/structured-data.ts";

const components = new URL(
  "../app/learn/pole-field/components/",
  import.meta.url
);

const read = (url: URL): string => readFileSync(url, "utf-8");

const JSX_EXT_PATTERN = /\.(?:jsx|tsx)$/u;
const ID_ATTR_PATTERN = /\bid="(?<id>[^"]+)"/gu;
const HOME_CARD_HREF_PATTERN = /href="\/#(?<target>[a-z0-9-]+)"/gu;

// The C++ the Field Guide shows is found in its file when the page is built, so code that moved needs no change here.
for (const [name, parts] of Object.entries(POLE_FIELD_EXCERPTS)) {
  void test(`the Field Guide's ${name} excerpt is the code in the repository today`, () => {
    for (const part of parts) {
      const { first, last } = locateQuote(readRepoFile(part.file), part);
      assert.equal(last - first + 1, part.lines.split("\n").length);
    }
  });
}

void test("each Field Guide excerpt is shown by one lab", () => {
  const labs = readdirSync(components)
    .filter((name) => name.endsWith(".tsx"))
    .map((name) => read(new URL(name, components)))
    .join("\n");
  for (const name of Object.keys(POLE_FIELD_EXCERPTS)) {
    assert.equal(labs.split(`name="${name}"`).length, 2, name);
  }
});

const SOURCE = [
  "// A header",
  "void other() { gain = 1.0; }",
  "",
  "void process() {",
  "    const double g = drive * 2.0;  // twice",
  "    out = in * g;",
  "}",
].join("\n");
const QUOTE = {
  file: "a.cpp",
  lines: "const double g = drive * 2.0;\nout = in * g;",
};

void test("a quote is found wherever its code stands, whatever is added around it or how it is indented", () => {
  assert.deepEqual(locateQuote(SOURCE, QUOTE), { first: 5, last: 6 });
  assert.deepEqual(
    locateQuote(
      `#include <cmath>\n\n${SOURCE.replaceAll("    ", "\t")}`,
      QUOTE
    ),
    { first: 7, last: 8 }
  );
  assert.deepEqual(
    locateQuote(SOURCE, { file: "a.cpp", fragment: "drive * 2.0" }),
    { first: 5, last: 5 }
  );
});

void test("a quote whose code changed, or that stands in two places, says what to do", () => {
  const edited = SOURCE.replace("in * g", "in * g * g");
  assert.throws(
    () => locateQuote(edited, QUOTE),
    /a\.cpp no longer holds the code a guide quotes\. .*quote it as it is now/u
  );
  assert.throws(
    () => locateQuote(`${SOURCE}\n${SOURCE}`, QUOTE),
    /a\.cpp holds this quote at lines 5, 12: quote more of the code/u
  );
  // A displayed line is quoted whole.
  assert.throws(
    () => locateQuote(SOURCE, { file: "a.cpp", lines: "out = in" }),
    /no longer holds/u
  );
});

void test("a guide links to the lines as they are in the commit the site was built from", () => {
  const at = { first: 5, last: 6 };
  assert.equal(
    sourceHref("https://github.com/x/y", "abc123", "a.cpp", at),
    "https://github.com/x/y/blob/abc123/a.cpp#L5-L6"
  );
  const [main, ...others] = POLE_FIELD_EXCERPTS.dipole;
  const { first, last } = locateQuote(readRepoFile(main.file), main);
  const excerpt = readPoleFieldExcerpts(STUDIO.repository, "abc123").dipole;
  assert.equal(excerpt.lines, `${first}-${last}`);
  assert.equal(
    excerpt.href,
    `${STUDIO.repository}/blob/abc123/${main.file}#L${first}-L${last}`
  );
  assert.ok(
    excerpt.code.startsWith(`// ${main.file}:${first}-${last}\n${main.lines}`)
  );
  for (const part of others) {
    const place = locateQuote(readRepoFile(part.file), part);
    assert.ok(
      excerpt.code.includes(
        `// ${part.note} (${part.file}:${place.first}-${place.last}):\n${part.lines}`
      )
    );
  }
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

  assert.ok(
    pluginIds.has("offer"),
    "Each guide links to its product’s offer section"
  );
});
