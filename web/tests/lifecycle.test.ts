import assert from "node:assert/strict";
import { readdirSync, readFileSync } from "node:fs";
import path from "node:path";
import { test } from "node:test";

import studio from "../../studio.json" with { type: "json" };
import robots from "../app/robots.ts";
import {
  ARCHIVE,
  EXPERIMENTS,
  isProductSlug,
  PRODUCTS,
  RELEASED_PRODUCTS,
} from "../lib/catalog.ts";
import { LAB_NOTES } from "../lib/lab.ts";
import { codenameRedirects, unlistedRedirects } from "../lib/redirects.ts";
import { buildSitemap } from "../lib/sitemap.ts";
import nextConfig from "../next.config.ts";

const web = new URL("../", import.meta.url);
const read = (file: string): string =>
  readFileSync(new URL(file, web), "utf-8");

void test("Afterbar is a free listed composer with the normal product, manual and download routes", async () => {
  assert.ok(isProductSlug("afterbar"));
  assert.equal(studio.products.afterbar.tier, "free");
  const redirects = await nextConfig.redirects?.();
  assert.ok(redirects);
  assert.ok(
    !redirects.some((item) => item.source.startsWith("/plugins/afterbar"))
  );
  const sitemap = new Set(
    buildSitemap([]).map(({ url }) => new URL(url).pathname)
  );
  for (const route of [
    "/plugins/afterbar",
    "/plugins/afterbar/manual",
    "/plugins/afterbar/changelog",
  ]) {
    assert.ok(sitemap.has(route), route);
  }
});

void test("the lab describes every experiment in studio.json, in one line each", () => {
  const experiments = EXPERIMENTS.map(({ slug }) => slug);
  const products: Record<string, { tier: string }> = studio.products;
  for (const slug of experiments) {
    assert.equal(
      products[slug]?.tier,
      "free",
      `${slug} is an experiment, and /lab says experiments are free: make its tier "free" in studio.json`
    );
  }
  for (const slug of experiments) {
    const note = LAB_NOTES[slug];
    assert.ok(
      note !== undefined && note.length > 0,
      `${slug} is an experiment in studio.json: give it a one-line description in LAB_NOTES in web/lib/lab.ts`
    );
    assert.ok(
      !note.includes("\n") && note.length <= 160,
      `LAB_NOTES.${slug} in web/lib/lab.ts is one line of at most 160 characters`
    );
  }
  for (const slug of Object.keys(LAB_NOTES)) {
    assert.ok(
      experiments.includes(slug),
      `LAB_NOTES in web/lib/lab.ts describes ${slug}, which is not an experiment in studio.json: remove it`
    );
  }
});

const UNLISTED = ["/archive", "/lab"];

void test("/archive and /lab are unlisted: noindex, out of the sitemap, and still crawlable", () => {
  const paths = buildSitemap([]).map(({ url }) => new URL(url).pathname);
  for (const page of UNLISTED) {
    assert.ok(
      !paths.some((pathname) => pathname.startsWith(page)),
      `${page} is in the sitemap: app/sitemap.ts lists only pages people should find`
    );
    assert.match(
      read(`app${page}/page.tsx`),
      /robots: \{ index: false \}/u,
      `app${page}/page.tsx's metadata says robots: { index: false }, so no search engine lists it`
    );
  }
  for (const { slug } of ARCHIVE) {
    assert.ok(
      !paths.some((pathname) => pathname.includes(`/${slug}`)),
      `${slug} is archived, so app/sitemap.ts leaves its old pages out`
    );
  }
  assert.deepEqual(
    robots().rules,
    { allow: "/", disallow: "/api/", userAgent: "*" },
    "app/robots.ts disallows nothing but /api/: a crawler kept out of /archive or /lab never reads their noindex"
  );
});

const sources = (folder: string): string[] =>
  readdirSync(new URL(folder, web), { encoding: "utf-8", recursive: true })
    .map((file) => `${folder}${file.split(path.sep).join("/")}`)
    .filter((file) => /\.tsx?$/u.test(file));

void test("no listed page links to /archive or /lab", () => {
  const unlisted = new Set([
    "app/archive/page.tsx",
    "app/lab/page.tsx",
    "app/unlisted-products.tsx",
    "lib/redirects.ts",
  ]);
  const link = /["'`]\/(?:archive|lab)(?=[#"'`/?]|$)/mu;
  for (const file of [...sources("app/"), ...sources("lib/")]) {
    if (unlisted.has(file)) {
      continue;
    }
    assert.doesNotMatch(
      read(file),
      link,
      `${file} links to /archive or /lab: they are unlisted, reached only from an archived product's old address or a link someone was given`
    );
  }
});

void test("an archived product's old pages redirect, for good, to its place on /archive", async () => {
  const redirects = (await nextConfig.redirects?.()) ?? [];
  const found = Array.isArray(redirects) ? redirects : [];
  for (const { slug } of ARCHIVE) {
    for (const source of [
      `/plugins/${slug}`,
      `/plugins/${slug}/manual`,
      `/plugins/${slug}/changelog`,
    ]) {
      assert.deepEqual(
        found.find((redirect) => redirect.source === source),
        { destination: `/archive#${slug}`, permanent: true, source },
        `next.config.ts redirects ${source} permanently to /archive#${slug}`
      );
    }
  }
});

void test("an experiment's product pages lead to /lab for now, a retired product's to /archive for good", () => {
  assert.deepEqual(
    unlistedRedirects(
      {
        building: { stage: "development" },
        sketch: { stage: "experiment" },
        sold: {},
      },
      { gone: {} }
    ).map(
      ({ destination, permanent, source }) =>
        `${source} -> ${destination}${permanent ? " for good" : ""}`
    ),
    [
      "/plugins/gone -> /archive#gone for good",
      "/plugins/gone/manual -> /archive#gone for good",
      "/plugins/gone/changelog -> /archive#gone for good",
      "/plugins/sketch -> /lab#sketch",
      "/plugins/sketch/manual -> /lab#sketch",
      "/plugins/sketch/changelog -> /lab#sketch",
    ],
    "unlistedRedirects in lib/redirects.ts: an experiment's plug-in links /plugins/<slug>/manual and /changelog, which exist only once it is released"
  );
});

void test("internal codenames permanently redirect to canonical brand URLs for every listed product", async () => {
  const redirects = (await nextConfig.redirects?.()) ?? [];
  const found = Array.isArray(redirects) ? redirects : [];
  for (const { slug, urlSlug } of PRODUCTS) {
    if (slug === urlSlug) {
      assert.equal(
        found.find((item) => item.source === `/plugins/${slug}`),
        undefined
      );
      continue;
    }
    for (const suffix of ["", "/manual", "/changelog", "/share-card.png"]) {
      assert.deepEqual(
        found.find((item) => item.source === `/plugins/${slug}${suffix}`),
        {
          destination: `/plugins/${urlSlug}${suffix}`,
          permanent: true,
          source: `/plugins/${slug}${suffix}`,
        }
      );
    }
  }
  const former = codenameRedirects([{ slug: "hba-g96", urlSlug: "hba-g96" }]);
  assert.deepEqual(
    former.map(({ destination, source }) => `${source} -> ${destination}`),
    ["tessera", "delaunay"].flatMap((old) =>
      ["", "/manual", "/changelog", "/share-card.png"].map(
        (page) => `/plugins/${old}${page} -> /plugins/hba-g96${page}`
      )
    ),
    "codenameRedirects sends every slug in factory/release/former-names.json to the product's page"
  );
  assert.ok(former.every(({ permanent }) => permanent));
  const allCodename = codenameRedirects(RELEASED_PRODUCTS, [
    { slug: "aperture" },
  ]);
  assert.ok(
    allCodename.some(
      (item) =>
        item.source === "/learn/aperture" &&
        item.destination === "/learn/lumenverb" &&
        item.permanent
    )
  );
});
