import assert from "node:assert/strict";
import { execFileSync } from "node:child_process";
import { readFileSync } from "node:fs";
import { test } from "node:test";

import { RELEASED_SLUGS, STUDIO } from "../lib/catalog.ts";
import {
  COPYRIGHT,
  INTRO_PRICE,
  INTRO_PRICE_KEEPS,
  INTRO_PRICE_NOTE,
  NEXT_EDITION_PROMISE,
  POSTAL_ADDRESS,
  PRICE_PROMISE,
  REFUND_DAYS,
  STEINBERG_TRADEMARKS,
  UPDATED,
} from "../lib/legal.ts";
import { manualDocument } from "../lib/manual-document.ts";
import { FOUNDER } from "../lib/press.ts";
import {
  BUNDLE,
  EDITION,
  formatPrice,
  nameOf,
  PLUGIN_PRICE,
  priceOf,
} from "../lib/store.ts";

const TEXTS: Record<string, string> = {
  "GPL-3.0-or-later": "GNU GENERAL PUBLIC LICENSE",
  "PolyForm-Noncommercial-1.0.0": "# PolyForm Noncommercial License 1.0.0",
};

const readPage = (file: string): string =>
  readFileSync(new URL(`../app/${file}`, import.meta.url), "utf-8");

void test("the terms of sale describe every plug-in's license: PolyForm Noncommercial for every paid one, GPL at most for free ones", () => {
  for (const slug of RELEASED_SLUGS) {
    const { license, tier } = STUDIO.products[slug];
    const expectedHeader = TEXTS[license];
    assert.ok(
      expectedHeader !== undefined,
      `${slug} is ${license}: app/terms/page.tsx only describes ${Object.keys(TEXTS).join(" and ")}`
    );
    if (tier === "paid") {
      assert.equal(
        license,
        "PolyForm-Noncommercial-1.0.0",
        `${slug} is paid, and app/terms/page.tsx says every paid plug-in is PolyForm-Noncommercial-1.0.0`
      );
    }
    const text = readFileSync(
      new URL(`../../products/${slug}/LICENSE`, import.meta.url),
      "utf-8"
    );
    const [firstLine] = text.trim().split("\n");
    assert.equal(
      firstLine?.trim(),
      expectedHeader,
      `products/${slug}/LICENSE is not the ${license} studio.json names`
    );
  }
  assert.ok(
    RELEASED_SLUGS.some((slug) => STUDIO.products[slug].tier === "paid")
  );
});

void test("the terms state the owner's price promises, and the FAQ and the bundle offer repeat them word for word", () => {
  const pages: [string, string[]][] = [
    ["terms/page.tsx", ["PRICE_PROMISE", "NEXT_EDITION_PROMISE"]],
    [
      "faq/page.tsx",
      [
        "PRICE_PROMISE",
        "NEXT_EDITION_PROMISE",
        "INTRO_PRICE",
        "INTRO_PRICE_KEEPS",
      ],
    ],
    ["page.tsx", ["NEXT_EDITION_PROMISE", "INTRO_PRICE", "INTRO_PRICE_KEEPS"]],
    ["support/page.tsx", ["INTRO_PRICE", "INTRO_PRICE_KEEPS"]],
    ["plugins/[slug]/page.tsx", ["INTRO_PRICE_NOTE"]],
  ];
  for (const [file, promises] of pages) {
    for (const promise of promises) {
      assert.ok(
        readPage(file).includes(`{${promise}}`),
        `app/${file} no longer renders ${promise} from lib/legal.ts: a promise made to buyers stays where they read it`
      );
    }
  }
});

void test("the terms say the bundle's price is introductory and will go up, and what buying at it keeps", () => {
  assert.ok(
    PRICE_PROMISE.includes(INTRO_PRICE) &&
      INTRO_PRICE.includes(INTRO_PRICE_NOTE) &&
      INTRO_PRICE.includes(formatPrice(priceOf(BUNDLE))),
    "PRICE_PROMISE, which the terms quote, must say the bundle's price is introductory and will go up: the FAQ and the offers only restate the terms"
  );
  assert.ok(
    PRICE_PROMISE.startsWith(
      `Single plugins stay at ${formatPrice(PLUGIN_PRICE)} all year`
    ),
    "PRICE_PROMISE must say what a single plugin costs, all year"
  );
  const nextEdition = NEXT_EDITION_PROMISE.replace(
    `Owners of ${nameOf(BUNDLE)} get `,
    ""
  ).replace(/\.$/u, "");
  for (const kept of [
    `every one released in ${EDITION}`,
    "every update we release to them for good",
    nextEdition,
    `${REFUND_DAYS}-day refund`,
  ]) {
    assert.ok(
      INTRO_PRICE_KEEPS.includes(kept),
      `INTRO_PRICE_KEEPS must name "${kept}": buying at the introductory price keeps every promise the terms make`
    );
  }
  assert.doesNotMatch(
    `${INTRO_PRICE} ${INTRO_PRICE_KEEPS}`,
    /\d{4}-\d{2}|\buntil\b|\bends\b|last chance|\bonly \d/iu,
    "the introductory price names no date, no new price and no countdown until the owner sets them"
  );
});

void test("the promise to the edition's owners is about the edition on sale and the next", () => {
  assert.ok(
    NEXT_EDITION_PROMISE.startsWith(`Owners of ${nameOf(BUNDLE)} get `) &&
      NEXT_EDITION_PROMISE.includes(
        `${STUDIO.store.bundle.name} ${EDITION + 1} `
      ),
    `studio.json's edition is now ${EDITION}: the promise to All Plugins 2027's owners still binds every 2027 sale, so keep it in the terms, and ask the owner what ${nameOf(BUNDLE)}'s owners are promised before changing NEXT_EDITION_PROMISE`
  );
});

void test("each policy page carries a real last-updated date that isn't in the future", () => {
  for (const [page, date] of Object.entries(UPDATED)) {
    assert.match(date, /^\d{4}-\d{2}-\d{2}$/u, page);
    assert.ok(
      new Date(date).getTime() <= Date.now(),
      `${page}'s date ${date} is in the future`
    );
  }
});

const pageText = (page: string): string =>
  readFileSync(new URL(`../app/${page}/page.tsx`, import.meta.url), "utf-8")
    .replaceAll(/\s+/gu, " ")
    .toLowerCase();

void test("the founder's note promises nothing for a year beside terms that give updates for good", () => {
  assert.ok(
    pageText("terms").includes(
      "every update we release to what you bought, for good"
    ),
    "app/terms/page.tsx no longer promises updates for good: check that the founder's note in app/about/page.tsx still agrees"
  );
  assert.ok(
    !pageText("about").includes("for the year"),
    "app/about/page.tsx: the founder's note says 'for the year' beside terms that give updates for good; only the founder can reword the note"
  );
});

void test("store.py loyalty quotes the promise the site makes to an edition's owners", () => {
  const script =
    "import sys; sys.path.insert(0, sys.argv[1]); import store; print(store.NEXT_EDITION_PROMISE); print(store.LOYALTY_FLOOR)";
  const [promise, floor] = execFileSync(
    "python3",
    [
      "-I",
      "-c",
      script,
      new URL("../../factory/release", import.meta.url).pathname,
    ],
    { encoding: "utf-8" }
  )
    .trim()
    .split("\n");
  assert.equal(
    promise,
    NEXT_EDITION_PROMISE,
    "factory/release/store.py NEXT_EDITION_PROMISE, which `store.py loyalty` holds its codes to, must be lib/legal.ts's: change both"
  );
  assert.ok(
    NEXT_EDITION_PROMISE.includes(`at least ${floor}% off`),
    "factory/release/store.py LOYALTY_FLOOR must be the percentage NEXT_EDITION_PROMISE names"
  );
});

// Steinberg's usage guidelines: a product that names VST or ASIO says whose trademark it is.
void test("every page and every installed manual says whose trademark a Steinberg format it names is", () => {
  const layout = readPage("layout.tsx");
  const sources = execFileSync(
    "git",
    ["grep", "-l", "ASIO", "--", "app", "lib"],
    {
      cwd: new URL("..", import.meta.url),
      encoding: "utf-8",
    }
  )
    .split("\n")
    .filter((file) => file !== "" && file !== "lib/legal.ts");
  assert.ok(
    layout.includes("{STEINBERG_TRADEMARKS.VST}"),
    "app/layout.tsx: the footer of every page must carry STEINBERG_TRADEMARKS.VST, since the site names VST3 throughout"
  );
  assert.ok(
    sources.length === 0 || layout.includes("{STEINBERG_TRADEMARKS.ASIO}"),
    `${sources.join(", ")} now name ASIO: add {STEINBERG_TRADEMARKS.ASIO} to the footer in app/layout.tsx`
  );
  for (const slug of RELEASED_SLUGS) {
    const closing = JSON.stringify(manualDocument(slug).install.closing);
    assert.ok(
      closing.includes(STEINBERG_TRADEMARKS.VST) && closing.includes(COPYRIGHT),
      `${slug}'s manual, which its installers carry, must close with the copyright line and Steinberg's VST line (lib/manual-document.ts)`
    );
  }
});

void test("the copyright line names the founder the site names", () => {
  assert.ok(
    COPYRIGHT.endsWith(FOUNDER),
    `lib/legal.ts says ${COPYRIGHT} and lib/press.ts says the founder is ${FOUNDER}`
  );
  assert.ok(
    readPage("layout.tsx").includes("{COPYRIGHT}"),
    "app/layout.tsx: the footer must carry the copyright line"
  );
});

void test("every page's footer gives the studio's postal address, which only lib/legal.ts spells out", () => {
  assert.ok(
    readPage("layout.tsx").includes("{POSTAL_ADDRESS}"),
    "app/layout.tsx: the footer of every page must carry POSTAL_ADDRESS"
  );
  const [street = ""] = POSTAL_ADDRESS.split(",");
  const spelled = execFileSync(
    "git",
    ["grep", "-l", "-F", street, "--", "app", "lib", "server", "scripts"],
    { cwd: new URL("..", import.meta.url), encoding: "utf-8" }
  )
    .split("\n")
    .filter((file) => file !== "");
  assert.deepEqual(
    spelled,
    ["lib/legal.ts"],
    "the postal address is written once, as POSTAL_ADDRESS in lib/legal.ts: import it where it is shown"
  );
});

void test("the privacy page documents the checkout cookie and support covers host troubleshooting and tested hosts", () => {
  const privacy = readPage("privacy/page.tsx");
  assert.ok(
    privacy.includes("BUYER_COOKIE"),
    "app/privacy/page.tsx must document the strictly necessary hba_buyer checkout cookie"
  );
  const support = readPage("support/page.tsx");
  for (const needle of [
    "AudioComponentRegistrar",
    "SmartScreen",
    "vulkaninfo",
    "CLAP_FOLDERS",
    "HOST_VERIFICATION",
  ]) {
    assert.ok(
      support.includes(needle),
      `app/support/page.tsx must cover ${needle}`
    );
  }
});
