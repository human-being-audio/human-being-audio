import assert from "node:assert/strict";
import { readdirSync, readFileSync } from "node:fs";
import path from "node:path";
import { test } from "node:test";

import studio from "../../studio.json" with { type: "json" };
import robots from "../app/robots.ts";
import { buildSitemap } from "../app/sitemap.ts";
import {
  ARCHIVE,
  EXPERIMENTS,
  isProductSlug,
  STAGES,
  STUDIO,
} from "../lib/catalog.ts";
import type { ArchivedProduct } from "../lib/catalog.ts";
import { LAB_NOTES } from "../lib/lab.ts";
import { unlistedRedirects } from "../lib/redirects.ts";
import {
  readCatalog,
  readExperiments,
  readFinalRelease,
  RELEASE_TAG,
} from "../lib/releases.ts";
import type { JsonReader } from "../lib/releases.ts";
import nextConfig from "../next.config.ts";

const web = new URL("../", import.meta.url);
const read = (file: string): string =>
  readFileSync(new URL(file, web), "utf-8");

void test("every released product in studio.json has a page, and nothing else does", () => {
  for (const [slug, stage] of STAGES) {
    if (stage === undefined) {
      assert.ok(
        isProductSlug(slug),
        `${slug} is released in studio.json but has no page: write its PRODUCT_DETAILS entry in web/lib/catalog.ts, or give it a "stage" in studio.json`
      );
    } else {
      assert.ok(
        !isProductSlug(slug),
        `${slug} has a page but its stage is "${stage}": remove its PRODUCT_DETAILS entry in web/lib/catalog.ts, or drop the stage from studio.json once it is released`
      );
      assert.ok(
        stage === "development" || stage === "experiment",
        `${slug}'s stage is "${stage}": studio.json knows "development" and "experiment", and a released product has none`
      );
    }
  }
});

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

void test("every archived product names its own final release and is no longer a product", () => {
  for (const { finalRelease, retired, slug } of ARCHIVE) {
    assert.ok(
      !STAGES.has(slug),
      `${slug} is in both studio.json's products and its archive: it is one or the other`
    );
    assert.equal(
      RELEASE_TAG.exec(finalRelease)?.groups?.slug,
      slug,
      `${slug}'s finalRelease in studio.json's archive is its own release tag, <slug>/v<version>`
    );
    assert.match(retired, /^\d{4}-\d{2}-\d{2}$/u);
  }
});

const sha = "a".repeat(40);
const digest = "b".repeat(64);
const prefix = `${STUDIO.repository}/releases/download/`;

const releaseOf = (
  slug: string,
  name: string,
  version: string,
  tag = `${slug}/v${version}`
) => {
  const stem = `${name.replaceAll(" ", "-")}-${version}`;
  const files = {
    linux: `${stem}-ubuntu-26.04-x86_64.tar.gz`,
    macos: `${stem}.pkg`,
    windows: `${stem}-windows-x64.exe`,
  };
  const asset = (file: string) => ({
    browser_download_url: `${prefix}${encodeURIComponent(tag)}/${file}`,
    digest: `sha256:${digest}`,
    name: file,
    size: 4,
  });
  return {
    record: {
      downloads: Object.fromEntries(
        Object.entries(files).map(([os, file]) => [
          os,
          { bytes: 4, file, sha256: digest },
        ])
      ),
      product: slug,
      source: sha,
      version,
    },
    row: {
      assets: [...Object.values(files), "release.json"].map(asset),
      published_at: "2026-12-09T12:00:00Z",
      tag_name: tag,
      target_commitish: sha,
    },
  };
};

const ARCHIVED: ArchivedProduct = {
  companions: [],
  finalRelease: "retired-thing/v2.2.2",
  license: "AGPL-3.0-or-later",
  name: "Retired Thing",
  retired: "2026-12-10",
  slug: "retired-thing",
};

void test("the catalogue reads only listed products' releases, and the lab only experiments'", async () => {
  const rows = [
    ...ARCHIVE.map(({ finalRelease, name, slug }) => ({
      ...releaseOf(
        slug,
        name,
        RELEASE_TAG.exec(finalRelease)?.groups?.version ?? "1.0.0"
      ).row,
    })),
    releaseOf("pole-field", "Pole Field", "1.0.0").row,
    releaseOf("unlisted-thing", "Unlisted Thing", "1.0.0").row,
  ];
  const reader: JsonReader = async (url) =>
    await Promise.resolve(
      url.includes("api.github.com")
        ? rows
        : releaseOf("pole-field", "Pole Field", "1.0.0").record
    );
  const listed = await readCatalog(reader);
  assert.deepEqual(
    listed.releases.map(({ product }) => product),
    ["pole-field"],
    "readCatalog in lib/releases.ts reads only the releases of products the site lists"
  );
  const experiments = await readExperiments(reader);
  assert.deepEqual(
    experiments.releases.map(({ product }) => product),
    [],
    "readExperiments in lib/releases.ts reads only experiments' releases"
  );
});

void test("an archived product's installers are read from its free release, each verified", async () => {
  const { record, row: built } = releaseOf(
    "retired-thing",
    "Retired Thing",
    "2.2.2",
    "archive/retired-thing/v2.2.2"
  );
  // As GitHub lists a release archive.py free publishes: tagged on main, with the final
  // release's record, whose source is that release's commit.
  const row = { ...built, target_commitish: "main" };
  const asked: string[] = [];
  const readerFor =
    (rowAt: unknown): JsonReader =>
    async (url) => {
      asked.push(url);
      return await Promise.resolve(
        url.startsWith("https://api.github.com/") ? rowAt : record
      );
    };
  const whole = await readFinalRelease(ARCHIVED, readerFor(row));
  assert.ok(
    asked.some((url) =>
      url.endsWith("/releases/tags/archive/retired-thing/v2.2.2")
    ),
    "readFinalRelease in lib/releases.ts reads archive/<finalRelease>, the release factory/release/archive.py free publishes"
  );
  assert.equal(
    whole.url,
    `${STUDIO.repository}/releases/tag/archive/retired-thing/v2.2.2`
  );
  assert.deepEqual(
    whole.downloads.map(({ os, url }) => [os, url !== undefined]),
    [
      ["macos", true],
      ["windows", true],
      ["linux", true],
    ]
  );

  const recordOnly = {
    ...row,
    assets: row.assets.filter(({ name }) => name === "release.json"),
  };
  await assert.rejects(
    readFinalRelease(ARCHIVED, readerFor(recordOnly)),
    "a free release holds every installer: one without them is not offered"
  );

  const [first, ...rest] = row.assets;
  assert.ok(first !== undefined);
  const tampered = {
    ...row,
    assets: [{ ...first, digest: `sha256:${"0".repeat(64)}` }, ...rest],
  };
  await assert.rejects(readFinalRelease(ARCHIVED, readerFor(tampered)));
  await assert.rejects(
    readFinalRelease(ARCHIVED, readerFor({ ...row, draft: true }))
  );
  await assert.rejects(
    readFinalRelease(
      ARCHIVED,
      readerFor({ ...row, tag_name: "retired-thing/v2.2.2" })
    ),
    "the final release itself is not the free one"
  );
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
