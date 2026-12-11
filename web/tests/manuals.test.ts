import assert from "node:assert/strict";
import { execFileSync, spawnSync } from "node:child_process";
import { existsSync, readFileSync } from "node:fs";
import { test } from "node:test";
import { fileURLToPath } from "node:url";

import { buildSitemap } from "../app/sitemap.ts";
import { isProductSlug, PRODUCTS, STUDIO } from "../lib/catalog.ts";
import {
  anchor,
  describe,
  familyKey,
  MANUALS,
  manualPath,
  moreAbout,
  PARAMETER_REFERENCES,
  rangeText,
  referenceSections,
} from "../lib/manuals.ts";
import {
  HISTORY_DEPTH,
  kitSections,
  MUTATE,
  MUTATES,
  ON_RENDER,
  PLAYED_CCS,
  quickStartFor,
} from "../lib/manuals/kit.ts";
import { pluginPath } from "../lib/structured-data.ts";

const repo = fileURLToPath(new URL("../../", import.meta.url));
const read = (filePath: string): string =>
  readFileSync(new URL(`../../${filePath}`, import.meta.url), "utf-8");
const KINDS = new Set(["continuous", "toggle", "choice"]);

void test("every plug-in has a parameter reference generated for it, readable as the manual lists it", () => {
  assert.deepEqual(
    Object.keys(PARAMETER_REFERENCES).toSorted(),
    PRODUCTS.map(({ slug }) => slug).toSorted()
  );
  for (const { slug } of PRODUCTS) {
    const { product, parameters } = PARAMETER_REFERENCES[slug];
    assert.equal(
      product,
      slug,
      `products/${slug}/docs/parameters.json names another product`
    );
    assert.ok(parameters.length > 0, `${slug} lists no parameters`);
    assert.equal(
      new Set(parameters.map(({ id }) => id)).size,
      parameters.length,
      `${slug} lists a parameter twice`
    );
    for (const parameter of parameters) {
      const where = `${slug} ${parameter.id}`;
      assert.ok(
        parameter.name.length > 0 &&
          parameter.section.length > 0 &&
          parameter.default.length > 0,
        `${where} lacks a name, section or default`
      );
      assert.ok(
        KINDS.has(parameter.kind),
        `${where} has kind ${parameter.kind}`
      );
      assert.equal(typeof parameter.automatable, "boolean", where);
      if (parameter.kind === "continuous") {
        assert.ok(
          parameter.min.length > 0 && parameter.max.length > 0,
          `${where} lacks its range`
        );
      } else {
        assert.ok(
          parameter.choices.length > 1,
          `${where} lists fewer than two choices`
        );
      }
      assert.ok(rangeText(parameter).length > 0, where);
    }
    // The kit's macro bar: every product's first eight parameters are its macros.
    assert.deepEqual(
      parameters.slice(0, 8).map(({ id, section }) => [id, section]),
      Array.from({ length: 8 }, (_, index) => [`macro${index + 1}`, "Macros"]),
      `${slug}'s first eight parameters are not its eight macros`
    );
    const anchors = referenceSections(PARAMETER_REFERENCES[slug]).map(
      ({ name }) => anchor(name)
    );
    assert.equal(
      new Set(anchors).size,
      anchors.length,
      `two of ${slug}'s sections share an anchor`
    );
  }
});

void test("a written manual describes every parameter, and nothing the plug-in does not have", () => {
  assert.deepEqual(
    Object.keys(MANUALS).toSorted(),
    PRODUCTS.map(({ slug }) => slug).toSorted(),
    "every plug-in in studio.json must have a written manual in web/lib/manuals.ts"
  );
  for (const [slug, manual] of Object.entries(MANUALS)) {
    assert.ok(
      isProductSlug(slug),
      `a manual for ${slug}, which is not in the catalogue`
    );
    if (manual === undefined) {
      continue;
    }
    const { parameters } = PARAMETER_REFERENCES[slug];
    for (const parameter of parameters) {
      assert.ok(
        describe(manual, parameter) !== undefined,
        `${slug}'s manual does not describe ${parameter.id}: give it a sentence in the product's param_help.h, or say what it does in web/lib/manuals/${slug}.ts`
      );
      const more = moreAbout(manual, parameter.id);
      assert.ok(
        parameter.description === undefined ||
          more === undefined ||
          !more.includes(parameter.description),
        `${slug}'s manual repeats the plug-in's own sentence for ${parameter.id}: keep only what it adds in web/lib/manuals/${slug}.ts`
      );
    }
    const keys = new Set(parameters.flatMap(({ id }) => [id, familyKey(id)]));
    for (const key of Object.keys(manual.parameters)) {
      assert.ok(
        keys.has(key),
        `${slug}'s manual describes ${key}, which its reference does not list`
      );
    }
  }
});

void test("a written manual's pages link every section of the reference, and only those", () => {
  for (const [slug, manual] of Object.entries(MANUALS)) {
    assert.ok(isProductSlug(slug), slug);
    if (manual === undefined) {
      continue;
    }
    assert.ok(
      manual.intro.length > 0 &&
        manual.quickStart.length > 0 &&
        manual.layout.length > 0 &&
        manual.pages.length > 0,
      slug
    );
    const sections = referenceSections(PARAMETER_REFERENCES[slug]).map(
      ({ name }) => name
    );
    const linked = manual.pages.flatMap((page) => page.sections ?? []);
    for (const section of linked) {
      assert.ok(
        sections.includes(section),
        `${slug}'s manual links ${section}, which its reference does not have`
      );
    }
    // The macros are the kit's, explained in the shared Macros section.
    for (const section of sections.filter((name) => name !== "Macros")) {
      assert.ok(
        linked.includes(section),
        `no page of ${slug}'s manual links its ${section} parameters`
      );
    }
  }
});

void test("every plug-in's manual has a quick start and the kit's shared sections", () => {
  for (const product of PRODUCTS) {
    const steps = MANUALS[product.slug]?.quickStart ?? quickStartFor(product);
    assert.ok(
      steps.length >= 3 && steps.every((step) => step.length > 0),
      product.slug
    );
    const shared = kitSections(product);
    assert.deepEqual(
      shared.map(({ id }) => id),
      ["presets", "macros", "modulation", "history", "values", "midi"]
    );
    for (const { body } of shared) {
      assert.ok(
        body.every((paragraph) => !paragraph.includes("undefined")),
        product.slug
      );
    }
  }
});

void test("the kit's sections say what the shared code does", () => {
  // Undo depth: the shared history's default, which every product keeps.
  assert.match(
    read("modules/core/include/hba/core/history.h"),
    new RegExp(`std::size_t kMaxDepth = ${HISTORY_DEPTH}>`, "u")
  );
  assert.equal(
    spawnSync(
      "git",
      ["grep", "-q", "-E", "History<[^<>]+, *[0-9]+>", "--", "products"],
      { cwd: repo }
    ).status,
    1,
    "a product sets its own undo depth: give HISTORY_DEPTH in web/lib/manuals/kit.ts a per-product value so its manual says so"
  );
  // MIDI learn refuses the controllers each product plays, as its processor tells the table.
  const PLAYED = new Map([
    ["kModWheelCc", 1],
    ["kSlideCc", 74],
    ["kSustainCc", 64],
  ]);
  for (const { slug } of PRODUCTS) {
    const header = [
      `products/${slug}/plugin/src/PluginProcessor.h`,
      `products/${slug}/src/PluginProcessor.h`,
    ].find((path) => existsSync(new URL(`../../${path}`, import.meta.url)));
    assert.ok(header !== undefined, `${slug} has no PluginProcessor.h`);
    // The reserved list, before any parameters the product refuses.
    const own =
      /hba::host::MidiLearn learn_\{\s*\*this,\s*\{(?<own>[^{}]*)\}/u.exec(
        read(header)
      )?.groups?.own;
    assert.ok(
      own !== undefined,
      `${header} does not give its processor MIDI learn (hba/host/midi_learn.h)`
    );
    // An hba::core constant the map does not know reads as -1, and fails.
    const ccs = [...own.matchAll(/hba::core::(?<constant>k\w+Cc)/gu)].map(
      ({ groups }) => PLAYED.get(groups?.constant ?? "") ?? -1
    );
    assert.deepEqual(
      ccs.toSorted((a, b) => a - b),
      [...PLAYED_CCS[slug]],
      `${slug}'s processor refuses other controllers than PLAYED_CCS in web/lib/manuals/kit.ts says: make them agree`
    );
  }
  // Mutate: the numbers the text quotes, and the products whose table marks what it may vary.
  const mutate = read("modules/core/include/hba/core/mutate.h");
  const constant = (name: string): number => {
    const value = new RegExp(`${name} = (?<value>[\\d.]+)f?;`, "u").exec(mutate)
      ?.groups?.value;
    assert.ok(value !== undefined, `hba/core/mutate.h has no ${name}`);
    return Number(value);
  };
  const amounts = /kMutateAmounts\{(?<list>[^}]*)\}/u.exec(mutate)?.groups
    ?.list;
  assert.deepEqual(
    amounts
      ?.split(",")
      .map((a) => Math.round(Number(a.trim().replace(/f$/u, "")) * 100)),
    [...MUTATE.amounts],
    "Mutate's amounts in hba/core/mutate.h and MUTATE in web/lib/manuals/kit.ts disagree: make them agree"
  );
  assert.equal(constant("kMutateDefaultAmount") * 100, MUTATE.start);
  assert.equal(constant("kMutateMaxRiseDb"), MUTATE.riseDb);
  assert.equal(constant("kMutateMaxFallDb"), MUTATE.fallDb);
  assert.equal(constant("kMutateDrawsPerPress"), MUTATE.tries);
  const marked = execFileSync(
    "git",
    ["grep", "-l", "-F", "mutateLevel(", "--", "products"],
    { cwd: repo, encoding: "utf-8" }
  )
    .split("\n")
    .filter((path) =>
      /^products\/[^/]+\/(?:plugin\/)?src\/PluginModel\.cpp$/u.test(path)
    )
    .map((path) => path.split("/")[1]);
  assert.deepEqual(
    [...new Set(marked)].toSorted(),
    [...MUTATES].toSorted(),
    "the products whose PluginModel implements Mutate (`mutateLevel(`) and MUTATES in web/lib/manuals/kit.ts disagree: make them agree"
  );
  // The top bar's CPU figure is every processor's, and ON RENDER is in the manual of each product that keeps one.
  for (const { slug } of PRODUCTS) {
    const path =
      [
        `products/${slug}/plugin/src/PluginProcessor.h`,
        `products/${slug}/src/PluginProcessor.h`,
      ].find((candidate) =>
        existsSync(new URL(`../../${candidate}`, import.meta.url))
      ) ?? "";
    const header = read(path);
    assert.match(
      header,
      /hba::host::CpuLoad cpuLoad;/u,
      `${slug}'s processor has no CPU figure for the top bar: give it an hba::host::CpuLoad cpuLoad (hba/host/cpu_load.h)`
    );
    assert.match(
      read(path.replace(/\.h$/u, ".cpp")),
      /cpuLoad\.prepare\(.*cpuLoad\.measure\(/su,
      `${slug}'s processor keeps a CPU figure it never measures: prepare it in prepareToPlay and hold cpuLoad.measure(...) from the top of processBlock`
    );
    const rendersHigher = /hba::host::RenderQuality renderQuality\{/u.test(
      header
    );
    assert.equal(
      JSON.stringify(MANUALS[slug] ?? {}).includes(ON_RENDER),
      rendersHigher,
      rendersHigher
        ? `${slug} offers ON RENDER: say ON_RENDER (web/lib/manuals/kit.ts) where its manual describes its Quality`
        : `${slug} offers no ON RENDER, but its manual says it does`
    );
  }
  // Presets live in Music/Human Being Audio/<the product's name>/Presets: the product names that folder itself, or
  // keeps the shared bank's, whose name studio/Product.h takes from studio.json.
  const bankFolder = 'studioUserDirectory(hba::product::name, "Presets")';
  assert.ok(
    read("modules/plugin-host/include/hba/host/studio_preset_bank.h").includes(
      bankFolder
    ),
    `StudioPresetBank keeps presets somewhere other than ${bankFolder}`
  );
  const mentions = (needle: string, slug: string): boolean => {
    const grep = spawnSync(
      "git",
      ["grep", "-q", "-F", needle, "--", `products/${slug}`],
      { cwd: repo, encoding: "utf-8" }
    );
    assert.ok(grep.status === 0 || grep.status === 1, grep.stderr);
    return grep.status === 0;
  };
  for (const { slug, name } of PRODUCTS) {
    const needle = `studioUserDirectory("${name}", "Presets")`;
    const onBank =
      mentions("StudioPresetBank<", slug) &&
      !mentions("File userDirectory(", slug);
    assert.ok(
      mentions(needle, slug) || onBank,
      `${slug} keeps its presets somewhere other than ${needle}`
    );
  }
});

const ABOUT_MANUAL_PATTERN = /manual = "@HBA_website@(?<manualPath>\/[^"]*)"/u;

void test("the editors' About pages, the plug-in pages and the sitemap reach each manual", () => {
  const template = read("cmake/Product.h.in");
  const about = ABOUT_MANUAL_PATTERN.exec(template)?.groups?.manualPath;
  assert.ok(about !== undefined, "Product.h.in no longer names the manual");
  for (const { slug } of PRODUCTS) {
    assert.equal(about.replace("@slug@", slug), manualPath(slug));
  }
  assert.ok(
    existsSync(
      new URL("../app/plugins/[slug]/manual/page.tsx", import.meta.url)
    ),
    "the manual's route moved"
  );
  assert.match(
    read("web/app/plugins/[slug]/page.tsx"),
    /href=\{manualPath\(slug\)\}/u
  );
  const urls = new Set(
    buildSitemap([]).map(({ url }) => new URL(url).pathname)
  );
  for (const { slug } of PRODUCTS) {
    assert.ok(
      urls.has(manualPath(slug)),
      `${slug}'s manual missing from the sitemap`
    );
    assert.equal(manualPath(slug), `${pluginPath(slug)}/manual`);
  }
  assert.ok(
    new URL(manualPath("datum"), STUDIO.website).href.startsWith(STUDIO.website)
  );
});
