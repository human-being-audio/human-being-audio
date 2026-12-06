import assert from "node:assert/strict";
import { execFileSync } from "node:child_process";
import { existsSync, readFileSync } from "node:fs";
import { test } from "node:test";
import { fileURLToPath } from "node:url";
import { PRODUCTS, PRODUCTS_BY_SLUG, STUDIO } from "../lib/catalog.mjs";
import { HISTORY_DEPTH, kitSections, quickStartFor } from "../lib/manuals/kit.mjs";
import {
  MANUALS,
  PARAMETER_REFERENCES,
  anchor,
  describe,
  familyKey,
  manualPath,
  rangeText,
  referenceSections,
} from "../lib/manuals.mjs";
import { pluginPath } from "../lib/structuredData.mjs";
import sitemap from "../app/sitemap.js";

const repo = fileURLToPath(new URL("../../", import.meta.url));
const read = (path) => readFileSync(new URL(`../../${path}`, import.meta.url), "utf8");
const KINDS = new Set(["continuous", "toggle", "choice"]);

test("every plug-in has a parameter reference generated for it, readable as the manual lists it", () => {
  assert.deepEqual(Object.keys(PARAMETER_REFERENCES).sort(), PRODUCTS.map(({ slug }) => slug).sort());
  for (const { slug } of PRODUCTS) {
    const { product, parameters } = PARAMETER_REFERENCES[slug];
    assert.equal(product, slug, `products/${slug}/docs/parameters.json names another product`);
    assert.ok(parameters.length > 0, `${slug} lists no parameters`);
    assert.equal(new Set(parameters.map(({ id }) => id)).size, parameters.length, `${slug} lists a parameter twice`);
    for (const parameter of parameters) {
      const where = `${slug} ${parameter.id}`;
      assert.ok(parameter.name && parameter.section && parameter.default, `${where} lacks a name, section or default`);
      assert.ok(KINDS.has(parameter.kind), `${where} has kind ${parameter.kind}`);
      assert.equal(typeof parameter.automatable, "boolean", where);
      if (parameter.kind === "continuous") assert.ok(parameter.min && parameter.max, `${where} lacks its range`);
      else assert.ok(parameter.choices.length > 1, `${where} lists fewer than two choices`);
      assert.ok(rangeText(parameter), where);
    }
    // The kit's macro bar: every product's first eight parameters are its macros.
    assert.deepEqual(
      parameters.slice(0, 8).map(({ id, section }) => [id, section]),
      Array.from({ length: 8 }, (_, i) => [`macro${i + 1}`, "Macros"]),
      `${slug}'s first eight parameters are not its eight macros`,
    );
    const anchors = referenceSections(PARAMETER_REFERENCES[slug]).map(({ name }) => anchor(name));
    assert.equal(new Set(anchors).size, anchors.length, `two of ${slug}'s sections share an anchor`);
  }
});

test("a written manual describes every parameter, and nothing the plug-in does not have", () => {
  for (const [slug, manual] of Object.entries(MANUALS)) {
    assert.ok(PRODUCTS_BY_SLUG[slug], `a manual for ${slug}, which is not in the catalogue`);
    const { parameters } = PARAMETER_REFERENCES[slug];
    for (const { id } of parameters) assert.ok(describe(manual, id), `${slug}'s manual does not describe ${id}`);
    const keys = new Set(parameters.flatMap(({ id }) => [id, familyKey(id)]));
    for (const key of Object.keys(manual.parameters))
      assert.ok(keys.has(key), `${slug}'s manual describes ${key}, which its reference does not list`);
  }
});

test("a written manual's pages link every section of the reference, and only those", () => {
  for (const [slug, manual] of Object.entries(MANUALS)) {
    assert.ok(manual.intro && manual.quickStart.length && manual.layout && manual.pages.length, slug);
    const sections = referenceSections(PARAMETER_REFERENCES[slug]).map(({ name }) => name);
    const linked = manual.pages.flatMap((page) => page.sections ?? []);
    for (const section of linked) assert.ok(sections.includes(section), `${slug}'s manual links ${section}, which its reference does not have`);
    // The macros are the kit's, explained in the shared Macros section.
    for (const section of sections.filter((name) => name !== "Macros"))
      assert.ok(linked.includes(section), `no page of ${slug}'s manual links its ${section} parameters`);
  }
});

test("every plug-in's manual has a quick start and the kit's shared sections", () => {
  for (const product of PRODUCTS) {
    const steps = MANUALS[product.slug]?.quickStart ?? quickStartFor(product);
    assert.ok(steps.length >= 3 && steps.every(Boolean), product.slug);
    const shared = kitSections(product);
    assert.deepEqual(
      shared.map(({ id }) => id),
      ["presets", "macros", "modulation", "history", "values"],
    );
    for (const { body } of shared) assert.ok(body.every((paragraph) => !paragraph.includes("undefined")), product.slug);
  }
});

test("the kit's sections say what the shared code does", () => {
  // Undo depth: the shared history's default, and Ligature's own.
  assert.match(read("modules/studio-ui/StudioHistory.h"), new RegExp(`std::size_t kMaxDepth = ${HISTORY_DEPTH.default}>`));
  assert.match(read("products/ligature/core/include/lg/document.h"), new RegExp(`History<Song, ${HISTORY_DEPTH.ligature}>`));
  // Presets live in Music/Human Being Audio/<the product's name>/Presets.
  for (const { slug, name } of PRODUCTS) {
    const needle = `studioUserDirectory("${name}", "Presets")`;
    const found = execFileSync("git", ["grep", "-l", "-F", needle, "--", `products/${slug}`], { cwd: repo, encoding: "utf8" });
    assert.ok(found.trim(), `${slug} keeps its presets somewhere other than ${needle}`);
  }
});

test("the editors' About pages, the plug-in pages and the sitemap reach each manual", () => {
  const template = read("modules/studio-ui/Product.h.in");
  const [, about] = template.match(/manual = "@HBA_website@(\/[^"]*)"/) ?? [];
  assert.ok(about, "Product.h.in no longer names the manual");
  for (const { slug } of PRODUCTS) assert.equal(about.replace("@slug@", slug), manualPath(slug));
  assert.ok(existsSync(new URL("../app/plugins/[slug]/manual/page.jsx", import.meta.url)), "the manual's route moved");
  assert.match(read("web/app/plugins/[slug]/page.jsx"), /href=\{manualPath\(slug\)\}/);
  const urls = sitemap().map(({ url }) => new URL(url).pathname);
  for (const { slug } of PRODUCTS) {
    assert.ok(urls.includes(manualPath(slug)), `${slug}'s manual missing from the sitemap`);
    assert.equal(manualPath(slug), `${pluginPath(slug)}/manual`);
  }
  assert.ok(new URL(manualPath("datum"), STUDIO.website).href.startsWith(STUDIO.website));
});
