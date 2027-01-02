import assert from "node:assert/strict";
import { execFileSync } from "node:child_process";
import { readdirSync, readFileSync } from "node:fs";
import { test } from "node:test";

import { STUDIO } from "../lib/catalog.ts";
import { FAQ_PATH, INSTALLER_FORMATS } from "../lib/faq.ts";
import { requirementsFor } from "../lib/requirements.ts";

const app = new URL("../app/", import.meta.url);
const read = (file: string): string =>
  readFileSync(new URL(file, app), "utf-8");

const BUY_LINK = /data-track="buy"/gu;
// SaleTerms renders FaqLink; the buy bar has no room for the terms, so it renders FaqLink itself.
const FAQ_BESIDE_BUY = /<(?:SaleTerms|FaqLink)\b/gu;

const sources = readdirSync(app, { recursive: true })
  .map(String)
  .filter((file) => file.endsWith(".tsx"));

void test("every Buy area links the buyers' questions", () => {
  assert.match(read("faq-link.tsx"), /href=\{FAQ_PATH\}/u);
  assert.match(read("sale-terms.tsx"), /<FaqLink \/>/u);
  const areas = sources.filter((file) =>
    read(file).includes('data-track="buy"')
  );
  assert.ok(
    areas.length >= 3,
    `expected the plug-in offer, the buy bar and the bundle to sell, found ${areas.join(", ")}`
  );
  for (const file of areas) {
    const source = read(file);
    const buys = source.match(BUY_LINK)?.length ?? 0;
    const faqs = source.match(FAQ_BESIDE_BUY)?.length ?? 0;
    // A single Buy area may offer both the individual plugin and the All Plugins bundle side by side,
    // so require at least one FAQ link per file (and two in page.tsx which has two separate Buy areas).
    const required = file === "page.tsx" ? buys : 1;
    assert.ok(
      faqs >= required,
      `app/${file} has ${buys} Buy link(s) but ${faqs} FAQ link(s): render <SaleTerms /> (or <FaqLink /> where the terms don't fit) beside each Buy area`
    );
  }
  assert.ok(
    sources.some((file) => file === "faq/page.tsx"),
    `app${FAQ_PATH}/page.tsx is missing`
  );
});

void test("the FAQ and support share the Pro Tools answer", () => {
  for (const file of ["faq/page.tsx", "support/page.tsx"]) {
    assert.match(read(file), /\{PRO_TOOLS_ANSWER\}/u);
    assert.doesNotMatch(read(file), /no AAX version/iu);
  }
  assert.match(read("faq/page.tsx"), /answer: PRO_TOOLS_ANSWER/u);
});

void test("AAX is offered once on Mac and Windows and only on signed releases", () => {
  for (const { platform, details } of requirementsFor(
    { slug: "nitride" },
    true
  )) {
    assert.deepEqual(
      STUDIO.platforms[platform].formats,
      INSTALLER_FORMATS[platform]
    );
    assert.equal(
      details.join(" ").match(/AAX/gu)?.length ?? 0,
      platform === "linux" ? 0 : 1
    );
  }
  for (const { details } of requirementsFor({ slug: "nitride" }, false)) {
    assert.doesNotMatch(details.join(" "), /AAX/u);
  }
  assert.ok(!STUDIO.formatsNotOffered.includes("AAX"));
});

void test("the FAQ's no-demo answer restates the support page's refund answer", () => {
  assert.match(
    read("faq/page.tsx"),
    /There is no demo version/u,
    "app/faq/page.tsx lost its trial answer"
  );
  const refund =
    /<summary>A refund<\/summary>(?<body>.*?)<\/details>/su.exec(
      read("support/page.tsx")
    )?.groups?.body ?? "";
  assert.match(
    refund,
    /There is no demo version: the refund is how you try a\s+plugin\./u,
    'the FAQ says there is no demo version, so app/support/page.tsx\'s "A refund" answer must say it too: "There is no demo version: the refund is how you try a plugin."'
  );
});

void test("the FAQ names the formats each platform's installer holds, as the release scripts build them", () => {
  const script =
    "import json, sys; sys.path.insert(0, sys.argv[1]); import release; print(json.dumps(release.PLATFORM_FORMATS))";
  const built: unknown = JSON.parse(
    execFileSync(
      "python3",
      [
        "-I",
        "-c",
        script,
        new URL("../../factory/release", import.meta.url).pathname,
      ],
      { encoding: "utf-8" }
    )
  );
  assert.deepEqual(
    built,
    INSTALLER_FORMATS,
    "lib/faq.ts INSTALLER_FORMATS must match factory/release/release.py PLATFORM_FORMATS, and app/faq/page.tsx's Pro Tools answer must still hold"
  );
});
