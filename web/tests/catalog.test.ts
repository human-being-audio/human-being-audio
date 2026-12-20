import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { readdir } from "node:fs/promises";
import { test } from "node:test";

import audioManifest from "../app/audioManifest.json" with { type: "json" };
import robots from "../app/robots.ts";
import { FORM_BUILDERS } from "../app/sculpture/forms/index.ts";
import {
  GESTURE_FORMS,
  gestureHint,
  TWIST_HINT,
} from "../app/sculpture/gestures.ts";
import {
  FAMILIES,
  isComposer,
  PRODUCT_SLUGS,
  PRODUCTS,
  RELEASED_PRODUCTS,
  SCULPTURE_FORMS,
  STUDIO,
} from "../lib/catalog.ts";
import { buildSitemap } from "../lib/sitemap.ts";
import { pluginPath } from "../lib/structured-data.ts";

void test("every released product has its sculpture form, field guide chapter and audioManifest clips", () => {
  assert.equal(PRODUCTS.length, PRODUCT_SLUGS.length);
  const validForms = new Set(SCULPTURE_FORMS.map((form) => form.id));
  for (const product of RELEASED_PRODUCTS) {
    assert.ok(
      product.name.length > 0 &&
        product.kind.length > 0 &&
        product.body.length > 0 &&
        product.alt.length > 0 &&
        product.credits.length > 0
    );
    assert.ok(
      Number.isFinite(product.hue) && product.hue >= 0 && product.hue < 360
    );
    assert.ok(
      validForms.has(product.form),
      `Unknown form ${product.form} for ${product.slug}`
    );
    const clips = audioManifest[product.slug];
    assert.ok(Array.isArray(clips), `No showcase clips for ${product.slug}`);
    assert.equal(clips.length, 6, `${product.slug} needs six showcase clips`);
  }
});

void test("a sculpture plays its own gesture exactly when it reads the hand, and its hint says so", () => {
  const released = new Set<string>(
    RELEASED_PRODUCTS.map((product) => product.form)
  );
  for (const form of Object.keys(FORM_BUILDERS)) {
    const source = readFileSync(
      new URL(`../app/sculpture/forms/${form}.ts`, import.meta.url),
      "utf-8"
    );
    const readsHand = /\bfollowHand\(/u.test(source);
    assert.equal(
      GESTURE_FORMS.includes(form),
      readsHand,
      readsHand
        ? `forms/${form}.ts reads the hand: list it with its hint in app/sculpture/gestures.ts, or the stage twists it as well`
        : `app/sculpture/gestures.ts lists ${form}, whose form never reads the hand: a drag would do nothing to it`
    );
    if (!readsHand) {
      assert.equal(gestureHint(form), TWIST_HINT);
    }
  }
  for (const form of GESTURE_FORMS) {
    assert.ok(released.has(form), `${form} is no released plug-in's form`);
    assert.match(
      gestureHint(form),
      /^[a-z ]+ · [a-z ]+$/u,
      `${form}'s hint: two short lowercase phrases, as "${TWIST_HINT}" is`
    );
    assert.notEqual(gestureHint(form), TWIST_HINT);
  }
  assert.equal(gestureHint(null), TWIST_HINT);
});

void test("each plug-in has its own sculpture, glyph, family and one-line tagline", () => {
  const forms = RELEASED_PRODUCTS.map((product) => product.form);
  assert.equal(
    new Set(forms).size,
    forms.length,
    "two plug-ins share a sculpture"
  );
  assert.deepEqual(
    Object.keys(FORM_BUILDERS).toSorted(),
    forms.toSorted(),
    "app/sculpture/forms/index.ts builds exactly the catalogue's forms"
  );
  const glyphs = readFileSync(
    new URL("../app/form-glyph.tsx", import.meta.url),
    "utf-8"
  );
  const drawn = [...glyphs.matchAll(/^ {2}(?<form>\w+):/gmu)]
    .map((match) => match.groups?.form)
    .filter((form): form is string => form !== undefined);
  assert.deepEqual(
    drawn.toSorted(),
    forms.toSorted(),
    "app/form-glyph.tsx draws exactly the catalogue's forms"
  );
  const families = new Set(FAMILIES.map((family) => family.id));
  for (const product of RELEASED_PRODUCTS) {
    assert.ok(families.has(product.family), `${product.slug} has no family`);
    assert.ok(
      product.tagline.length > 0 && product.tagline.length <= 90,
      `${product.slug} needs a tagline of at most 90 characters`
    );
  }
});

void test("the sitemap lists every plug-in page, support, the FAQ, about, the press kit, how we build and the policies, and robots.txt points at it", () => {
  const urls = buildSitemap([]).map(({ url }) => new URL(url));
  for (const { slug } of PRODUCTS) {
    assert.ok(
      urls.some((url) => url.pathname === pluginPath(slug)),
      `${slug} missing from the sitemap`
    );
  }
  for (const pagePath of [
    "/plugins",
    "/support",
    "/faq",
    "/about",
    "/press",
    "/how-we-build",
    "/terms",
    "/privacy",
  ]) {
    assert.ok(
      urls.some((url) => url.pathname === pagePath),
      `${pagePath} missing from the sitemap`
    );
  }
  assert.ok(urls.every((url) => url.origin === new URL(STUDIO.website).origin));
  assert.equal(robots().sitemap, new URL("/sitemap.xml", STUDIO.website).href);
});

void test("every product’s catalog credits match the factory bank shipped in products/*/presets", async () => {
  await Promise.all(
    RELEASED_PRODUCTS.map(async (product) => {
      if (isComposer(product.slug)) {
        assert.ok(product.credits.includes("example"));
        assert.ok(!product.credits.includes("factory presets"));
        return;
      }
      const presetDir = new URL(
        `../../products/${product.slug}/presets/`,
        import.meta.url
      );
      const entries = await readdir(presetDir);
      const presetCount = entries.filter((name) =>
        name.endsWith(".json")
      ).length;
      assert.ok(
        product.credits.includes(`${presetCount} factory presets`),
        `Preset count mismatch for ${product.slug}: disk has ${presetCount}, credits say "${product.credits}"`
      );
    })
  );
  const counts = await Promise.all(
    ["patterns", "fills", "presets"].map(async (directory) => {
      const entries = await readdir(
        new URL(`../../products/cutline/${directory}/`, import.meta.url)
      );
      return entries.filter((name) => name.endsWith(".json")).length;
    })
  );
  const cutline = RELEASED_PRODUCTS.find(({ slug }) => slug === "cutline");
  assert.ok(cutline !== undefined);
  const [patterns, fills, presets] = counts;
  assert.ok(cutline.credits.includes(`${patterns} patterns`));
  assert.ok(cutline.credits.includes(`${fills} fills`));
  assert.ok(cutline.credits.includes(`${presets} factory presets`));
});
