import assert from "node:assert/strict";
import { existsSync, readFileSync } from "node:fs";
import { test } from "node:test";

import {
  isComposer,
  isProductSlug,
  isReleasedSlug,
  RELEASED_PRODUCTS,
  STUDIO,
} from "../lib/catalog.ts";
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
  MICROTUNING,
  MUTATE,
  MUTATES,
  ON_RENDER,
  PLAYED_CCS,
  quickStartFor,
} from "../lib/manuals/kit.ts";
import { FACTORY_PRESETS } from "../lib/presets.ts";
import { codenameRedirects } from "../lib/redirects.ts";
import { buildSitemap } from "../lib/sitemap.ts";
import { pluginPath } from "../lib/structured-data.ts";

const read = (filePath: string): string =>
  readFileSync(new URL(`../../${filePath}`, import.meta.url), "utf-8");
const KINDS = new Set(["continuous", "toggle", "choice"]);

void test("a manual that counts the factory presets counts the bank's", () => {
  for (const { slug } of RELEASED_PRODUCTS) {
    for (const [text, count] of JSON.stringify(MANUALS[slug]).matchAll(
      /\b(?<count>\d+) factory presets\b/gu
    )) {
      assert.equal(
        Number(count),
        FACTORY_PRESETS[slug].total,
        `lib/manuals/${slug}.ts says "${text}": products/${slug}/presets holds ${FACTORY_PRESETS[slug].total}`
      );
    }
  }
});

void test("each manual teaches track examples from shipped sounds and links the controls it uses", () => {
  for (const { slug } of RELEASED_PRODUCTS) {
    const examples = MANUALS[slug]?.examples;
    assert.ok(
      examples && examples.length >= 2,
      `Give ${slug} two worked track examples`
    );
    const presets = new Set(
      FACTORY_PRESETS[slug].categories.flatMap((group) => group.presets)
    );
    const ids = new Set(
      PARAMETER_REFERENCES[slug].parameters.map(({ id }) => id)
    );
    const anchors = new Set<string>();
    for (const example of examples) {
      const where = `${slug} • ${example.title}`;
      const key = anchor(example.title);
      assert.ok(key && !anchors.has(key), `Give ${where} a distinct title`);
      anchors.add(key);
      if ("start" in example) {
        assert.ok(isComposer(slug), where);
        assert.equal(example.start, "Try example");
      } else {
        assert.ok(
          presets.has(example.preset),
          `Start ${where} on a shipped preset. Check "${example.preset}"`
        );
      }
      assert.ok(
        example.setup.trim() &&
          example.steps.length &&
          example.steps.every((step) => step.trim()) &&
          example.listen.trim(),
        `Give ${where} a setup, steps and a listening check`
      );
      assert.ok(
        example.controls.length &&
          new Set(example.controls).size === example.controls.length,
        `Link each control once in ${where}`
      );
      for (const id of example.controls) {
        assert.ok(
          ids.has(id),
          `Check the control "${id}" in ${where} against products/${slug}/docs/parameters.json`
        );
      }
    }
  }
});

// "from 20.0 ms to 1.20 s", or "from −18.0 to +12.0 dB": the first value takes the second's unit where it has none.
const RANGE =
  /\bfrom (?<from>[+−]?[\d.]+) ?(?<fromUnit>kHz|Hz|ms|s|dB|%)? to (?<to>[+−]?[\d.]+) ?(?<unit>kHz|Hz|ms|s|dB|%)/u;
const UNITS = new Map([
  ["%", { kind: "%", scale: 1 }],
  ["dB", { kind: "dB", scale: 1 }],
  ["Hz", { kind: "Hz", scale: 1 }],
  ["kHz", { kind: "Hz", scale: 1000 }],
  ["ms", { kind: "ms", scale: 1 }],
  ["s", { kind: "ms", scale: 1000 }],
]);

const readValue = (
  text: string
): { kind: string; value: number } | undefined => {
  const [number = "", name = ""] = text
    .replaceAll("−", "-")
    .replaceAll("%", " %")
    .split(/ +/u);
  const unit = UNITS.get(name);
  return unit && { kind: unit.kind, value: Number(number) * unit.scale };
};

void test("a range a manual gives a parameter is the one the plug-in has", () => {
  for (const { slug } of RELEASED_PRODUCTS) {
    for (const parameter of PARAMETER_REFERENCES[slug].parameters) {
      const said = RANGE.exec(
        moreAbout(MANUALS[slug], parameter.id) ?? ""
      )?.groups;
      if (said === undefined || parameter.kind !== "continuous") {
        continue;
      }
      for (const [written, real] of [
        [`${said.from} ${said.fromUnit ?? said.unit}`, parameter.min],
        [`${said.to} ${said.unit}`, parameter.max],
      ].map((pair) => pair.map(readValue))) {
        assert.ok(
          written === undefined ||
            real === undefined ||
            written.kind !== real.kind ||
            Math.abs(written.value - real.value) <= Math.abs(real.value) / 100,
          `lib/manuals/${slug}.ts gives ${parameter.id} ${said.from} to ${said.to} ${said.unit}: the plug-in has ${rangeText(parameter)}`
        );
      }
    }
  }
});

void test("every plug-in has a parameter reference generated for it, readable as the manual lists it", () => {
  assert.deepEqual(
    Object.keys(PARAMETER_REFERENCES).toSorted(),
    RELEASED_PRODUCTS.map(({ slug }) => slug).toSorted()
  );
  for (const { slug } of RELEASED_PRODUCTS) {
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
    if (isComposer(slug)) {
      assert.deepEqual(
        parameters.map(({ id, name }) => [id, name]),
        [["audition", "Audition level"]]
      );
      assert.ok(
        read(`products/${slug}/Processor.cpp`).includes(
          'juce::ParameterID{"audition", 1}, "Audition level", 0.f, 1.f, 1.f'
        )
      );
    } else {
      assert.deepEqual(
        parameters.slice(0, 8).map(({ id, section }) => [id, section]),
        Array.from({ length: 8 }, (_, index) => [
          `macro${index + 1}`,
          "Macros",
        ]),
        `${slug}'s first eight parameters are not its eight macros`
      );
    }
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
    RELEASED_PRODUCTS.map(({ slug }) => slug).toSorted(),
    "every plug-in in studio.json must have a written manual in web/lib/manuals.ts"
  );
  for (const [slug, manual] of Object.entries(MANUALS)) {
    assert.ok(
      isReleasedSlug(slug),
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
    assert.ok(isReleasedSlug(slug), slug);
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
  for (const product of RELEASED_PRODUCTS) {
    const steps = MANUALS[product.slug]?.quickStart ?? quickStartFor(product);
    assert.ok(
      steps.length >= 3 && steps.every((step) => step.length > 0),
      product.slug
    );
    const shared = kitSections(product);
    assert.deepEqual(
      shared.map(({ id }) => id),
      isComposer(product.slug)
        ? []
        : ["presets", "macros", "modulation", "history", "values", "midi"]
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
  // MIDI learn refuses the controllers each product plays, as its processor tells the table.
  const PLAYED = new Map([
    ["kModWheelCc", 1],
    ["kFootPedalCc", 4],
    ["kSlideCc", 74],
    ["kSustainCc", 64],
  ]);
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
  // Presets live in Music/Human Being Audio/<the product's name>/Presets: the product names that folder itself, or
  // keeps the shared bank's, whose name studio/Product.h takes from studio.json.
  const bankFolder = 'studioUserDirectory(hba::product::name, "Presets")';
  assert.ok(
    read("modules/plugin-host/include/hba/host/studio_preset_bank.h").includes(
      bankFolder
    ),
    `StudioPresetBank keeps presets somewhere other than ${bankFolder}`
  );
  const marked: string[] = [];
  for (const { slug, name } of RELEASED_PRODUCTS) {
    if (isComposer(slug)) {
      continue;
    }
    const processor = slug === "kindred" ? "Processor" : "PluginProcessor";
    const source = [`products/${slug}/plugin/src`, `products/${slug}/src`].find(
      (dir) =>
        existsSync(new URL(`../../${dir}/${processor}.h`, import.meta.url))
    );
    assert.ok(source !== undefined, `${slug} has no PluginProcessor.h`);
    const header = read(`${source}/${processor}.h`);
    assert.match(
      header,
      /hba::core::History<[^<>,]+>/u,
      `${slug} must use the default undo depth or specify its own in web/lib/manuals/kit.ts`
    );
    // The reserved list, before any parameters the product refuses.
    const own =
      /hba::host::MidiLearn learn_\{\s*\*this,\s*\{(?<own>[^{}]*)\}/u.exec(
        header
      )?.groups?.own;
    assert.ok(
      own !== undefined,
      `${source}/${processor}.h does not give its processor MIDI learn (hba/host/midi_learn.h)`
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
    if (read(`${source}/PluginModel.cpp`).includes("mutateLevel(")) {
      marked.push(slug);
    }
    assert.match(
      header,
      /hba::host::CpuLoad cpuLoad;/u,
      `${slug}'s processor has no CPU figure for the top bar: give it an hba::host::CpuLoad cpuLoad (hba/host/cpu_load.h)`
    );
    assert.match(
      read(`${source}/${processor}.cpp`),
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
    const microtuned = /hba::host::TuningHost tuning\{/u.test(header);
    assert.equal(
      JSON.stringify(MANUALS[slug] ?? {}).includes(MICROTUNING),
      microtuned,
      microtuned
        ? `${slug} offers microtuning: say MICROTUNING (web/lib/manuals/kit.ts) where its manual describes its Voicing`
        : `${slug} offers no microtuning, but its manual says it does`
    );
    const presets = read(`${source}/Presets.h`);
    const onBank =
      presets.includes("StudioPresetBank<") &&
      !presets.includes("File userDirectory(");
    const needle = `studioUserDirectory("${name}", "${slug === "kindred" ? "Kits" : "Presets"}")`;
    assert.ok(
      onBank ||
        presets.includes(needle) ||
        read(`${source}/Presets.cpp`).includes(needle),
      `${slug} keeps its presets somewhere other than ${needle}`
    );
  }
  assert.deepEqual(
    marked.toSorted(),
    [...MUTATES].toSorted(),
    "the products whose PluginModel implements Mutate (`mutateLevel(`) and MUTATES in web/lib/manuals/kit.ts disagree: make them agree"
  );
});

const ABOUT_MANUAL_PATTERN = /manual = "@HBA_website@(?<manualPath>\/[^"]*)"/u;

void test("the editors' About pages, the plug-in pages and the sitemap reach each manual", () => {
  const template = read("cmake/Product.h.in");
  const about = ABOUT_MANUAL_PATTERN.exec(template)?.groups?.manualPath;
  if (about === undefined) {
    throw new Error("Product.h.in no longer names the manual");
  }
  const redirects = codenameRedirects(RELEASED_PRODUCTS);
  for (const { slug } of RELEASED_PRODUCTS) {
    const baked: string = about.replace("@slug@", slug);
    const canonical = manualPath(slug);
    if (baked !== canonical) {
      assert.deepEqual(
        redirects.find((item) => item.source === baked),
        { destination: canonical, permanent: true, source: baked },
        `${baked} from cmake/Product.h.in must permanently redirect to ${canonical}`
      );
    }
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
  for (const { slug } of RELEASED_PRODUCTS) {
    assert.equal(
      urls.has(manualPath(slug)),
      isProductSlug(slug),
      `${slug}'s manual is in the sitemap exactly when the site lists ${slug}`
    );
    assert.equal(manualPath(slug), `${pluginPath(slug)}/manual`);
  }
  assert.ok(
    new URL(manualPath("kick-stencil"), STUDIO.website).href.startsWith(
      STUDIO.website
    )
  );
});
