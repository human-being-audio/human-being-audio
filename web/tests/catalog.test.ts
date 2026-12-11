import assert from "node:assert/strict";
import { execFileSync } from "node:child_process";
import { readFileSync } from "node:fs";
import { readdir } from "node:fs/promises";
import { test } from "node:test";
import { fileURLToPath } from "node:url";

import audioManifest from "../app/audioManifest.json" with { type: "json" };
import robots from "../app/robots.ts";
import { FORM_BUILDERS } from "../app/sculpture/forms/index.ts";
import { buildSitemap } from "../app/sitemap.ts";
import {
  FAMILIES,
  FIELD_GUIDE_CHAPTERS,
  isProductSlug,
  PRODUCT_SLUGS,
  PRODUCTS,
  SCULPTURE_FORMS,
  STUDIO,
} from "../lib/catalog.ts";
import type { Platform, ProductSlug } from "../lib/catalog.ts";
import { readCatalog, readProductReleaseForPage } from "../lib/releases.ts";
import { pluginPath } from "../lib/structured-data.ts";

interface ReleaseManifestAsset {
  file: string;
  bytes: number;
  sha256: string;
}

interface ReleaseManifestFixture {
  product: ProductSlug;
  version: string;
  source: string;
  downloads: Record<Platform, ReleaseManifestAsset>;
}

interface MockAsset {
  name: string;
  size?: number;
  digest?: string;
  browser_download_url: string;
}

interface MockRow {
  tag_name: string;
  published_at?: string;
  target_commitish: string;
  html_url?: string;
  assets: MockAsset[];
}

const isRecord = (value: unknown): value is Record<string, unknown> =>
  typeof value === "object" && value !== null;

const parseAsset = (value: unknown): ReleaseManifestAsset => {
  if (
    !isRecord(value) ||
    typeof value.file !== "string" ||
    typeof value.bytes !== "number" ||
    typeof value.sha256 !== "string"
  ) {
    throw new Error("Invalid fixture asset");
  }
  return { bytes: value.bytes, file: value.file, sha256: value.sha256 };
};

const readFactoryManifests = (): ReleaseManifestFixture[] => {
  const script = fileURLToPath(
    new URL("release_manifests.py", import.meta.url)
  );
  const parsed: unknown = JSON.parse(
    execFileSync("python3", [script], { encoding: "utf-8" })
  );
  if (!Array.isArray(parsed)) {
    throw new TypeError("Expected array from release_manifests.py");
  }
  return parsed.map((item): ReleaseManifestFixture => {
    if (
      !isRecord(item) ||
      typeof item.product !== "string" ||
      !isProductSlug(item.product) ||
      typeof item.version !== "string" ||
      typeof item.source !== "string" ||
      !isRecord(item.downloads)
    ) {
      throw new Error("Invalid factory release manifest");
    }
    return {
      downloads: {
        macos: parseAsset(item.downloads.macos),
        windows: parseAsset(item.downloads.windows),
        linux: parseAsset(item.downloads.linux),
      },
      product: item.product,
      source: item.source,
      version: item.version,
    };
  });
};

void test("every listed product has its sculpture form, field guide chapter and audioManifest clips", () => {
  assert.equal(PRODUCTS.length, PRODUCT_SLUGS.length);
  const validForms = new Set(SCULPTURE_FORMS.map((form) => form.id));
  for (const product of PRODUCTS) {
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
    assert.ok(
      FIELD_GUIDE_CHAPTERS.some(
        (chapter) =>
          chapter.slug === product.slug && chapter.hue === product.hue
      ),
      `Missing or hue-drifted field guide chapter for ${product.slug}`
    );
  }
});

void test("each plug-in has its own sculpture, glyph, family and one-line tagline", () => {
  const forms = PRODUCTS.map((product) => product.form);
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
  for (const product of PRODUCTS) {
    assert.ok(families.has(product.family), `${product.slug} has no family`);
    assert.ok(
      product.tagline.length > 0 && product.tagline.length <= 90,
      `${product.slug} needs a tagline of at most 90 characters`
    );
  }
});

void test("the sitemap lists every plug-in page, support, the FAQ, about, the press kit and the policies, and robots.txt points at it", () => {
  const urls = buildSitemap([]).map(({ url }) => new URL(url));
  for (const { slug } of PRODUCTS) {
    assert.ok(
      urls.some((url) => url.pathname === pluginPath(slug)),
      `${slug} missing from the sitemap`
    );
  }
  for (const pagePath of [
    "/support",
    "/faq",
    "/about",
    "/press",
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

const repo = STUDIO.repository;
const sha = "a".repeat(40);
const digest = "b".repeat(64);

const fixture = (
  slug: ProductSlug = "livecut-redux",
  version = "1.0.1"
): { row: MockRow; record: ReleaseManifestFixture } => {
  const stem = `${slug === "tract-form" ? "Tract-Form" : "Livecut-Redux"}-${version}`;
  const tag = `${slug}/v${version}`;
  const prefix = `${repo}/releases/download/${encodeURIComponent(tag)}/`;
  const files: Record<Platform, string> = {
    linux: `${stem}-ubuntu-26.04-x86_64.tar.gz`,
    macos: `${stem}.pkg`,
    windows: `${stem}-windows-x64.exe`,
  };
  const row: MockRow = {
    assets: [...Object.values(files), "release.json"].map((name) => ({
      browser_download_url: `${prefix}${name}`,
      digest: `sha256:${digest}`,
      name,
      size: 4,
    })),
    html_url: `${repo}/releases/tag/${tag}`,
    published_at: "2026-11-21T12:00:00Z",
    tag_name: tag,
    target_commitish: sha,
  };
  const record: ReleaseManifestFixture = {
    downloads: {
      linux: { bytes: 4, file: files.linux, sha256: digest },
      macos: { bytes: 4, file: files.macos, sha256: digest },
      windows: { bytes: 4, file: files.windows, sha256: digest },
    },
    product: slug,
    source: sha,
    version,
  };
  return { record, row };
};

void test("empty studio, drafts, previews and archive tags supply no download", async () => {
  const { row } = fixture();
  assert.deepEqual(
    await readCatalog(
      async () =>
        await Promise.resolve([
          { ...row, draft: true },
          { ...row, prerelease: true },
          { ...row, tag_name: "archive/livecut-redux/tags/v1.0.0" },
        ])
    ),
    { errors: new Map(), releases: [] }
  );
});

void test("each product resolves to its highest public numeric version across pages", async () => {
  const older = fixture();
  const newer = fixture("livecut-redux", "1.0.10");
  const other = fixture("tract-form", "0.2.0");
  const rows = Array.from({ length: 100 }, () => older.row);
  const { releases: result } = await readCatalog(async (url) => {
    if (url.endsWith("page=1")) {
      return await Promise.resolve(rows);
    }
    if (url.endsWith("page=2")) {
      return await Promise.resolve([newer.row, other.row]);
    }
    if (url.includes("Tract-Form") || url.includes("tract-form")) {
      return await Promise.resolve(other.record);
    }
    return await Promise.resolve(newer.record);
  });
  assert.deepEqual(
    result.map((entry) => entry.version),
    ["1.0.10", "0.2.0"]
  );
  assert.equal(result[0]?.downloads.length, 3);
});

void test("one plug-in reads only its newest manifest and keeps its first publication date", async () => {
  const first = fixture("tract-form", "1.0.0");
  first.row.published_at = "2024-01-01T12:00:00Z";
  const latest = fixture("tract-form", "2.0.0");
  const other = fixture();
  const reads: string[] = [];
  const { release, unavailable } = await readProductReleaseForPage(
    "tract-form",
    async (url) => {
      if (url.includes("api.github.com")) {
        return await Promise.resolve([first.row, other.row, latest.row]);
      }
      reads.push(url);
      return await Promise.resolve(
        url.includes("tract-form") ? latest.record : other.record
      );
    }
  );
  assert.deepEqual(reads, [
    `${repo}/releases/download/tract-form%2Fv2.0.0/release.json`,
  ]);
  assert.equal(unavailable, false);
  assert.equal(release?.firstDate, "2024-01-01");
  assert.equal(release?.version, "2.0.0");
});

void test("a missing release and an unreadable release give different checkout states", async (t) => {
  const { row } = fixture();
  const logged = t.mock.method(console, "error", () => null);
  const missing = await readProductReleaseForPage(
    "tract-form",
    async () => await Promise.resolve([row])
  );
  assert.deepEqual(missing, { release: undefined, unavailable: false });
  assert.equal(logged.mock.callCount(), 0);
  const broken = await readProductReleaseForPage(
    "livecut-redux",
    async (url) =>
      await Promise.resolve(url.includes("api.github.com") ? [row] : {})
  );
  assert.deepEqual(broken, { release: undefined, unavailable: true });
  assert.equal(logged.mock.callCount(), 1);
});

void test("a full twentieth page still has a next page", async () => {
  const { row, record } = fixture();
  const full = Array.from({ length: 100 }, () => ({ draft: true }));
  let pages = 0;
  const { releases } = await readCatalog(async (url) => {
    if (!url.includes("api.github.com")) {
      return await Promise.resolve(record);
    }
    pages += 1;
    return await Promise.resolve(pages <= 20 ? full : [row]);
  });
  assert.equal(pages, 21);
  assert.equal(releases[0]?.product, record.product);
});

void test("invalid asset digest, source, size or old repository URL fails explicitly", async () => {
  const mutations: ((item: {
    row: MockRow;
    record: ReleaseManifestFixture;
  }) => void)[] = [
    (item) => {
      const [first] = item.row.assets;
      if (first !== undefined) {
        first.digest = `sha256:${"0".repeat(64)}`;
      }
    },
    (item) => {
      item.record.source = "c".repeat(40);
    },
    (item) => {
      item.record.downloads.windows.bytes = 15;
    },
    (item) => {
      const [first] = item.row.assets;
      if (first !== undefined) {
        first.browser_download_url =
          "https://github.com/seandearnaley/livecut/releases/download/v1/file.pkg";
      }
    },
    (item) => {
      const manifest = item.row.assets.at(3);
      if (manifest !== undefined) {
        manifest.browser_download_url = "https://example.com/release.json";
      }
    },
    (item) => {
      item.row.assets.pop();
    },
  ];
  await Promise.all(
    mutations.map(async (mutate) => {
      const item = fixture();
      mutate(item);
      const { releases, errors } = await readCatalog(
        async (url) =>
          await Promise.resolve(
            url.includes("api.github.com") ? [item.row] : item.record
          )
      );
      assert.deepEqual(releases, []);
      assert.deepEqual([...errors.keys()], ["livecut-redux"]);
    })
  );
});

void test("release-list failures are reported for the whole catalogue", async () => {
  await assert.rejects(
    readCatalog(
      async () => await Promise.reject(new Error("list fetch failed"))
    ),
    /list fetch failed/u
  );
  await assert.rejects(
    readCatalog(async () => await Promise.resolve({})),
    /Expected a GitHub release list/u
  );
});

void test("one invalid factory manifest withholds only that product’s three download links", async () => {
  const records = readFactoryManifests();
  const manifests = new Map<string, ReleaseManifestFixture>();
  const rows: MockRow[] = records.map((record) => {
    const tag = `${record.product}/v${record.version}`;
    const base = `${repo}/releases/download/${encodeURIComponent(tag)}/`;
    manifests.set(`${base}release.json`, record);
    const assets: MockAsset[] = Object.values(record.downloads).map(
      ({ file, bytes, sha256 }) => ({
        browser_download_url: `${base}${file}`,
        digest: `sha256:${sha256}`,
        name: file,
        size: bytes,
      })
    );
    assets.push({
      browser_download_url: `${base}release.json`,
      name: "release.json",
    });
    return { assets, tag_name: tag, target_commitish: record.source };
  });
  const broken = records.find((record) => record.product === "cutline");
  assert.ok(broken !== undefined);
  broken.downloads.linux.sha256 = "0".repeat(64);
  const { releases, errors } = await readCatalog(
    async (url) =>
      await Promise.resolve(
        url.startsWith("https://api.github.com/") ? rows : manifests.get(url)
      )
  );

  assert.deepEqual([...errors.keys()], ["cutline"]);
  const cutlineError = errors.get("cutline");
  assert.ok(cutlineError !== undefined);
  assert.match(cutlineError.message, /cutline\/v/u);
  assert.deepEqual(
    releases.map((entry) => entry.product),
    PRODUCT_SLUGS.filter((slug) => slug !== "cutline")
  );
  for (const release of releases) {
    const row = rows.find(
      (entry) => entry.tag_name === `${release.product}/v${release.version}`
    );
    assert.ok(row !== undefined);
    const paid = STUDIO.products[release.product].tier === "paid";
    // A paid product's installers still on its release keep a verified url, marked as the
    // store's: the page links them only where this deployment doesn't sell it.
    assert.deepEqual(
      release.downloads.map((asset) => asset.url),
      row.assets.slice(0, 3).map((asset) => asset.browser_download_url)
    );
    assert.deepEqual(
      release.downloads.map((asset) => Boolean(asset.store)),
      [paid, paid, paid]
    );
    assert.deepEqual(
      release.downloads.map((asset) => asset.os),
      ["macos", "windows", "linux"]
    );
  }
  assert.equal(
    releases.flatMap((entry) => entry.downloads).length,
    (PRODUCT_SLUGS.length - 1) * 3
  );
});

void test("a paid installer left on a release must still match its record", async () => {
  const records = readFactoryManifests();
  const record = records.find(
    ({ product }) => STUDIO.products[product].tier === "paid"
  );
  assert.ok(record !== undefined);
  const tag = `${record.product}/v${record.version}`;
  const base = `${repo}/releases/download/${encodeURIComponent(tag)}/`;
  const assets: MockAsset[] = Object.values(record.downloads).map(
    ({ file, bytes, sha256 }) => ({
      browser_download_url: `${base}${file}`,
      digest: `sha256:${sha256}`,
      name: file,
      size: bytes,
    })
  );
  const [firstAsset] = assets;
  assert.ok(firstAsset !== undefined);
  firstAsset.digest = `sha256:${"0".repeat(64)}`;
  assets.push({
    browser_download_url: `${base}release.json`,
    name: "release.json",
  });
  const row: MockRow = {
    assets,
    tag_name: tag,
    target_commitish: record.source,
  };
  const { releases, errors } = await readCatalog(
    async (url) =>
      await Promise.resolve(
        url.startsWith("https://api.github.com/") ? [row] : record
      )
  );
  assert.deepEqual(releases, []);
  assert.deepEqual([...errors.keys()], [record.product]);
});

void test("a paid release without public installers still resolves from its record", async () => {
  const records = readFactoryManifests();
  const record = records.find(
    ({ product }) => STUDIO.products[product].tier === "paid"
  );
  assert.ok(record !== undefined);
  const tag = `${record.product}/v${record.version}`;
  const base = `${repo}/releases/download/${encodeURIComponent(tag)}/`;
  const row: MockRow = {
    assets: [
      { browser_download_url: `${base}release.json`, name: "release.json" },
    ],
    tag_name: tag,
    target_commitish: record.source,
  };
  const {
    releases: [release],
    errors,
  } = await readCatalog(
    async (url) =>
      await Promise.resolve(
        url.startsWith("https://api.github.com/") ? [row] : record
      )
  );
  assert.equal(errors.size, 0);
  assert.ok(release !== undefined);
  assert.deepEqual(
    release.downloads.map(({ os, store, url }) => [
      os,
      Boolean(store),
      Boolean(url),
    ]),
    [
      ["macos", true, false],
      ["windows", true, false],
      ["linux", true, false],
    ]
  );
});

void test("a free release still needs every installer on GitHub", async () => {
  const records = readFactoryManifests();
  const record = records.find(
    ({ product }) => STUDIO.products[product].tier === "free"
  );
  assert.ok(record !== undefined);
  const tag = `${record.product}/v${record.version}`;
  const base = `${repo}/releases/download/${encodeURIComponent(tag)}/`;
  const { linux } = record.downloads;
  const row: MockRow = {
    assets: [
      {
        browser_download_url: `${base}${linux.file}`,
        digest: `sha256:${linux.sha256}`,
        name: linux.file,
        size: linux.bytes,
      },
      { browser_download_url: `${base}release.json`, name: "release.json" },
    ],
    tag_name: tag,
    target_commitish: record.source,
  };
  const { releases, errors } = await readCatalog(
    async (url) =>
      await Promise.resolve(
        url.startsWith("https://api.github.com/") ? [row] : record
      )
  );
  assert.deepEqual(releases, []);
  assert.deepEqual([...errors.keys()], [record.product]);
});

void test("the CI credential only accompanies release API requests", async (t) => {
  const { row, record } = fixture();
  t.mock.method(
    globalThis,
    "fetch",
    async (input: string | URL | Request, init?: RequestInit) => {
      const targetUrl =
        typeof input === "string" || input instanceof URL
          ? input.toString()
          : input.url;
      const apiRequest = new URL(targetUrl).origin === "https://api.github.com";
      assert.equal(
        new Headers(init?.headers).get("authorization"),
        apiRequest ? "Bearer test-token" : null
      );
      return await Promise.resolve(Response.json(apiRequest ? [row] : record));
    }
  );
  const previous = process.env.STUDIO_RELEASES_TOKEN;
  process.env.STUDIO_RELEASES_TOKEN = "test-token";
  t.after(() => {
    if (previous === undefined) {
      delete process.env.STUDIO_RELEASES_TOKEN;
    } else {
      process.env.STUDIO_RELEASES_TOKEN = previous;
    }
  });
  const {
    releases: [release],
  } = await readCatalog();
  assert.ok(release !== undefined);
  assert.equal(release.downloads.length, 3);
});

void test("every product’s catalog credits match the factory bank shipped in products/*/presets", async () => {
  await Promise.all(
    PRODUCTS.map(async (product) => {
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
  const cutline = PRODUCTS.find(({ slug }) => slug === "cutline");
  assert.ok(cutline !== undefined);
  const [patterns, fills, presets] = counts;
  assert.ok(cutline.credits.includes(`${patterns} patterns`));
  assert.ok(cutline.credits.includes(`${fills} fills`));
  assert.ok(cutline.credits.includes(`${presets} factory presets`));
});
