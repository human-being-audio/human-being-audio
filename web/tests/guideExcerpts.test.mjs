import assert from "node:assert/strict";
import { readFileSync, readdirSync } from "node:fs";
import { test } from "node:test";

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
