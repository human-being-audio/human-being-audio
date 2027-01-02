import assert from "node:assert/strict";
import { existsSync, readFileSync } from "node:fs";
import path from "node:path";
import { test } from "node:test";

import { Layer } from "effect";

import {
  GET as getPng,
  HEAD as headPng,
} from "../app/press/[slug]/[shot]/route.ts";
import {
  isReleasedSlug,
  PRODUCTS,
  PRODUCT_SLUGS,
  RELEASED_SLUGS,
  STUDIO,
} from "../lib/catalog.ts";
import { PRODUCT_CREDITS, SHARED_CREDITS } from "../lib/credits.ts";
import { readEvidence, readRepoFile, repoRoot } from "../lib/evidence-fs.ts";
import { countTests, parsePluginval, testMacros } from "../lib/evidence.ts";
import nativeSources from "../lib/native-sources.json" with { type: "json" };
import {
  audioDemos,
  factsAsOf,
  formatsLine,
  FTC_ENDORSEMENT_GUIDES,
  FTC_INFLUENCERS,
  licenceSentence,
  pngPath,
  pressShots,
  shotForPng,
  studioDescription,
} from "../lib/press.ts";
import { pressPng, requestedShot } from "../server/press.ts";
import { capturedLogs, runWith } from "./effect.ts";

const web = path.resolve(import.meta.dirname, "..");
const page = (route: string): string =>
  readFileSync(path.join(web, "app", route, "page.tsx"), "utf-8");

const png = async (
  slug: string,
  shot: string,
  method: "GET" | "HEAD" = "GET"
): Promise<Response> =>
  await (method === "GET" ? getPng : headPng)(
    new Request(`https://example.com/press/${slug}/${shot}`, { method }),
    { params: Promise.resolve({ shot, slug }) }
  );

void test("the press kit's studio paragraph leads with AI assistance and public source, from the catalogue", () => {
  const [first = "", ...rest] = studioDescription();
  assert.match(first, /written with AI coding agents/u);
  assert.match(first, /tested by people/u);
  assert.match(first, /full source is public/u);
  const text = [first, ...rest].join(" ");
  assert.ok(text.includes("Sean Dearnaley"), "the kit names its human contact");
  for (const { name, tier } of PRODUCTS) {
    if (tier === "free") {
      assert.ok(text.includes(name), `${name} is free and the kit says so`);
    }
  }
  assert.doesNotMatch(licenceSentence(), /-or-later/u);
  for (const { license } of PRODUCTS) {
    assert.ok(
      ["GPL-3.0-or-later", "PolyForm-Noncommercial-1.0.0"].includes(license),
      `${license}: give it a name in lib/press.ts's LICENCE_NAMES`
    );
  }
});

void test("the press kit names every format on the systems that build it", () => {
  const line = formatsLine();
  for (const platform of Object.values(STUDIO.platforms)) {
    for (const format of platform.formats) {
      const name = format === "AU" ? "Audio Unit" : format;
      assert.ok(
        line.includes(format === "Standalone" ? "standalone app" : name),
        `${format} missing from "${line}"`
      );
    }
  }
  assert.equal(
    line,
    "VST3, CLAP and standalone app on macOS, Windows and Ubuntu 26.04; Audio Unit on macOS; AAX (Pro Tools) on macOS and Windows"
  );
});

void test("the kit is dated by its newest release, not by when it was built", () => {
  assert.equal(factsAsOf([]), undefined);
  assert.equal(
    factsAsOf([{ date: "2026-12-01" }, { date: "" }, { date: "2026-12-09" }]),
    "2026-12-09"
  );
});

void test("every listed plug-in has screenshots, each downloadable as a PNG, and audio demos", async () => {
  for (const slug of PRODUCT_SLUGS) {
    const shots = pressShots(slug);
    assert.ok(shots.length > 0, `${slug} has no press screenshot`);
    for (const shot of shots) {
      const file = path.posix.basename(pngPath(slug, shot));
      assert.equal(shotForPng(slug, file)?.src, shot.src);
      assert.ok(existsSync(path.join(web, "public", shot.src)), shot.src);
    }
    const audio = audioDemos(slug);
    assert.ok(audio.length > 0, `${slug} has no audio demo`);
    for (const { src } of audio) {
      assert.ok(existsSync(path.join(web, "public", src)), src);
    }
  }
  const [lead] = pressShots("kick-stencil");
  assert.ok(lead !== undefined);
  const response = await png(
    "kick-stencil",
    path.posix.basename(pngPath("kick-stencil", lead))
  );
  assert.equal(response.status, 200);
  assert.equal(response.headers.get("Content-Type"), "image/png");
  assert.equal(response.headers.get("X-Robots-Tag"), "noindex, noimageindex");
  assert.equal(
    response.headers.get("Link"),
    `<${new URL(lead.src, STUDIO.website).href}>; rel="canonical"`
  );
  const bytes = new Uint8Array(await response.arrayBuffer());
  assert.deepEqual(
    [...bytes.subarray(0, 8)],
    [0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a]
  );
  assert.equal(new DataView(bytes.buffer).getUint32(16), lead.width);
  const missing = await Promise.all(
    [
      ["kick-stencil", "missing.png"],
      ["kick-stencil", "..%2F..%2Fpackage.json"],
      ["ligature", "01-live-session-neuro.png"],
    ].map(async ([slug = "", shot = ""]) => {
      const answer = await png(slug, shot);
      return answer.status;
    })
  );
  assert.deepEqual(missing, [404, 404, 404]);
});

void test("a HEAD of a press PNG answers as its GET does, without converting the picture", async () => {
  const [lead] = pressShots("kick-stencil");
  assert.ok(lead !== undefined);
  const file = path.posix.basename(pngPath("kick-stencil", lead));
  const [get, head] = await Promise.all([
    png("kick-stencil", file),
    png("kick-stencil", file, "HEAD"),
  ]);
  assert.equal(head.status, 200);
  assert.equal(head.body, null);
  assert.deepEqual(
    [...head.headers],
    [...get.headers].filter(([name]) => name !== "content-length")
  );
  const answers = await Promise.all(
    PRODUCTS.flatMap(({ slug }) =>
      pressShots(slug).map(async (shot) => {
        const answer = await png(
          slug,
          path.posix.basename(pngPath(slug, shot)),
          "HEAD"
        );
        return `${slug} ${shot.src} ${answer.status}`;
      })
    )
  );
  assert.ok(answers.length > PRODUCTS.length);
  assert.deepEqual(
    answers.filter((answer) => !answer.endsWith(" 200")),
    []
  );
  const missing = await Promise.all(
    [
      ["kick-stencil", "missing.png"],
      ["kick-stencil", "..%2F..%2Fpackage.json"],
      ["ligature", "01-live-session-neuro.png"],
    ].map(async ([slug = "", shot = ""]) => {
      const answer = await png(slug, shot, "HEAD");
      return answer.status;
    })
  );
  assert.deepEqual(missing, [404, 404, 404]);
});

void test("a press PNG whose WebP can't be read or converted answers 500, and the log names the picture", async () => {
  const [lead] = pressShots("kick-stencil");
  assert.ok(lead !== undefined);
  const file = path.posix.basename(pngPath("kick-stencil", lead));
  const found = await runWith(
    Layer.empty,
    requestedShot(Promise.resolve({ shot: file, slug: "kick-stencil" }))
  );
  const failures: [() => Promise<Buffer>, string][] = [
    [async () => await Promise.reject(new Error("ENOENT")), "read"],
    [
      async () => await Promise.resolve(Buffer.from("not a picture")),
      "converted",
    ],
  ];
  await Promise.all(
    failures.map(async ([read, step]) => {
      const logs = capturedLogs();
      const response = await runWith(logs.layer, pressPng(found, read, {}));
      assert.equal(response.status, 500, step);
      assert.equal(logs.logs.length, 1, step);
      assert.equal(logs.logs[0]?.level, "Error", step);
      assert.match(
        logs.logs[0]?.text ?? "",
        new RegExp(`kick-stencil/${file}.* ${step}`, "u")
      );
    })
  );
});

void test("the review copy offer carries the FTC's disclosure rule and links its own pages", () => {
  const press = page("press").replaceAll(/\s+/gu, " ");
  assert.ok(FTC_ENDORSEMENT_GUIDES.startsWith("https://www.ftc.gov/"));
  assert.ok(FTC_INFLUENCERS.startsWith("https://www.ftc.gov/"));
  assert.match(press, /in the video itself, not only in its description/u);
  assert.match(press, /FTC_ENDORSEMENT_GUIDES/u);
  assert.match(press, /FTC_INFLUENCERS/u);
  for (const match of press.matchAll(/<a\b[^>]*pngPath\([^>]*>/gu)) {
    assert.match(
      match[0],
      /rel="nofollow"/u,
      "press PNG links should carry rel=nofollow so crawlers don't spider dynamic conversions"
    );
  }
});

void test("pluginval's strictness and version are read from the script every release runs", () => {
  const script = readRepoFile("factory/release/pluginval.sh");
  assert.deepEqual(parsePluginval(script), {
    strictness: 10,
    version: /^version=(?<version>\S+)$/mu.exec(script)?.groups?.version,
  });
  assert.throws(() =>
    parsePluginval(
      "version=v1\n--strictness-level 10 x\n--strictness-level 5 y\n"
    )
  );
});

void test("tests are counted per plug-in: truth by tag or file, speed by a clock read, shared macros by what they make", () => {
  const macros = testMacros([
    [
      "// TEST_CASE in a comment is not one the macro makes",
      "#define HBA_PAIR_TESTS(table)                    \\",
      '    TEST_CASE("first", "[reference]") { a(table); } \\',
      '    TEST_CASE("second", "[reference]") { b(table); }',
      "#define NOT_A_TEST(x) (x)",
    ].join("\n"),
  ]);
  assert.deepEqual([...macros], [["HBA_PAIR_TESTS", 2]]);
  const counts = countTests(
    [
      {
        file: "tests/engine/EngineTests.cpp",
        text: [
          'TEST_CASE("Host bypass nulls against dry audio", "[plugin]") {}',
          'TEST_CASE("The picture is the sound",',
          '          "[engine][truth]") {}',
          'TEST_CASE("Runs faster than real time", "[engine][timing]") {',
          "    const auto start = std::chrono::steady_clock::now();",
          "    play();",
          "    const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();",
          "}",
          'TEST_CASE("Cuts land on the host\'s grid", "[timing][grid]") { cut(); }',
          'TEST_CASE("A worker answers in time", "[plugin]") {',
          "    // steady_clock::now() and duration<double> in a comment time nothing",
          "}",
          '// TEST_CASE("commented out") is not a test',
          '/* TEST_CASE("nor in a block") {} */',
          'TEST_CASE("Fuzz: random blocks stay finite") {}',
          "HBA_PAIR_TESTS(kTable)",
        ].join("\n"),
      },
      {
        file: "tests/engine/PictureTruthTests.cpp",
        text: 'TEST_CASE("Filter curve matches the probe", "[engine]") {}',
      },
    ],
    3,
    macros
  );
  assert.deepEqual(counts, {
    cases: 9,
    fuzz: 1,
    nulls: 1,
    scripts: 3,
    speed: 1,
    truth: 2,
  });
});

void test("the products' shared test macros are found where modules/*/testing defines them", () => {
  const macros = testMacros(nativeSources.testMacros.map(readRepoFile));
  for (const name of ["HBA_PARAMETER_REFERENCE_TESTS", "HBA_MUTATE_TESTS"]) {
    assert.ok((macros.get(name) ?? 0) > 0, `${name} makes no TEST_CASE`);
  }
});

void test("every released plug-in's tests are counted from the repository", () => {
  const evidence = readEvidence(RELEASED_SLUGS);
  assert.equal(evidence.pluginval.strictness, 10);
  assert.ok(evidence.sharedTests > 0);
  assert.deepEqual([...readEvidence().products.keys()], PRODUCT_SLUGS);
  for (const slug of RELEASED_SLUGS) {
    const counts = evidence.products.get(slug);
    assert.ok(
      counts !== undefined && counts.cases > 0,
      `${slug} has no TEST_CASE in its tests/`
    );
    assert.ok(
      counts !== undefined && counts.scripts > 0,
      `${slug} has no scripted editor session`
    );
  }
  for (const { header } of SHARED_CREDITS) {
    assert.ok(
      (evidence.headerUsers[header] ?? []).length > 0,
      `no released plug-in includes hba/dsp/${header}: drop its credit`
    );
  }
});

void test("every credit is cited, in those words, by the file it names", () => {
  const root = repoRoot();
  const credits = [
    ...Object.entries(PRODUCT_CREDITS).flatMap(([slug, list]) => {
      assert.ok(isReleasedSlug(slug), `${slug} is not a released plug-in`);
      return list ?? [];
    }),
    ...SHARED_CREDITS,
  ];
  for (const { cites, source, work } of credits) {
    const file = path.join(root, source);
    assert.ok(existsSync(file), `${work}: ${source} is gone`);
    assert.ok(
      readFileSync(file, "utf-8").includes(cites),
      `${work}: ${source} no longer says "${cites}". Update or drop the credit in lib/credits.ts`
    );
  }
});

void test("the press and build pages make no craft or emulation claims", () => {
  for (const route of ["press", "how-we-build"]) {
    const text = page(route);
    assert.doesNotMatch(text, /hand[- ]?crafted|handmade|hand-made/iu, route);
    assert.doesNotMatch(text, /emulat|modelled on the|modeled on the/iu, route);
  }
});
