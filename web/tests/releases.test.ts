import assert from "node:assert/strict";
import { execFileSync } from "node:child_process";
import { once } from "node:events";
import { createServer } from "node:http";
import { test } from "node:test";
import { fileURLToPath } from "node:url";

import { Layer, Schema } from "effect";
import type { Effect } from "effect";
import { FetchHttpClient } from "effect/http";

import formerNames from "../../factory/release/former-names.json" with { type: "json" };
import {
  ARCHIVE,
  EXPERIMENTS,
  isProductSlug,
  PRODUCT_SLUGS,
  RELEASED_SLUGS,
  STUDIO,
} from "../lib/catalog.ts";
import type { ArchivedProduct, Platform, ProductSlug } from "../lib/catalog.ts";
import {
  api,
  installerFile,
  RELEASE_PLATFORMS,
  RELEASE_TAG,
} from "../lib/releases.ts";
import { PAID_SLUGS } from "../lib/store.ts";
import { readCiManifests } from "../server/ci-manifests.ts";
import type { Github } from "../server/github.ts";
import { GithubLive } from "../server/github.ts";
import { ReleaseManifest } from "../server/release-manifest.ts";
import {
  readCatalog,
  readExperiments,
  readExperimentsForPage,
  readFinalRelease,
  readFinalReleasesForPage,
  readProductReleaseForPage,
  readProductReleaseHistory,
  readReleasesForPage,
  releasesInMonth,
} from "../server/releases.ts";
import {
  after,
  capturedLogs,
  environment,
  fakeFetch,
  runWith,
} from "./effect.ts";
import { PAID_ONLY } from "./listing.ts";

// GitHub on a fake fetch. `answer` gives the body for each URL, the API's and a release's files
// alike, as JSON, or a Response of its own; a URL it leaves undefined is GitHub's 404.
const githubAnswering = (
  answer: (url: string, request: Request) => unknown,
  variables: Record<string, string> = {}
) => {
  const fetch = fakeFetch(async (request) => {
    const body = await answer(request.url, request);
    if (body instanceof Response) {
      return body;
    }
    return body === undefined
      ? new Response("Not Found", { status: 404 })
      : Response.json(body);
  });
  const logs = capturedLogs();
  return {
    calls: fetch.calls,
    layer: GithubLive.pipe(
      Layer.provideMerge(
        Layer.mergeAll(
          FetchHttpClient.layer,
          fetch.layer,
          environment(variables),
          logs.layer
        )
      )
    ),
    logs: logs.logs,
  };
};

const readWith = async <A, E>(
  answer: (url: string) => unknown,
  program: Effect.Effect<A, E, Github>
): Promise<A> => await runWith(githubAnswering(answer).layer, program);

const isApi = (url: string): boolean => url.startsWith(`${api}/`);

const pageOf = (url: string): string | null =>
  new URL(url).searchParams.get("page");

// An error's own text and that of every cause beneath it.
const causes = (error: unknown): string => {
  const found: string[] = [];
  let at: unknown = error;
  while (at instanceof Error) {
    found.push(String(at));
    at = at.cause;
  }
  return found.join(" <- ");
};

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
  id?: number;
  name: string;
  size?: number;
  digest?: string;
  browser_download_url: string;
}

interface MockRow {
  tag_name: string;
  draft?: boolean;
  prerelease?: boolean;
  published_at?: string;
  target_commitish: string;
  html_url?: string;
  assets: MockAsset[];
}

// release.json of a released product, listed or not, as factory/release/release.py writes it.
const FactoryManifests = Schema.fromJsonString(
  Schema.Array(
    Schema.Struct({
      ...ReleaseManifest.fields,
      product: Schema.Literals(RELEASED_SLUGS),
    })
  )
);

// Read once: a decoded record is never changed, so the tests share them.
const factoryManifests = Schema.decodeSync(FactoryManifests)(
  execFileSync(
    "python3",
    [fileURLToPath(new URL("release_manifests.py", import.meta.url))],
    { encoding: "utf-8" }
  )
);

void test("signed installers keep their published name across a rename", () => {
  assert.equal(
    installerFile("Subprint", "2.1.3", "macos"),
    "Lineage-2.1.3.pkg"
  );
  assert.equal(
    installerFile("Subprint", "2.1.4", "macos"),
    "Subprint-2.1.4.pkg"
  );
  assert.equal(
    installerFile("Kick Stencil", "1.2.3", "windows"),
    "Datum-1.2.3-windows-x64.exe"
  );
  assert.equal(
    installerFile("Kick Stencil", "1.2.10", "windows"),
    "Kick-Stencil-1.2.10-windows-x64.exe"
  );
});

void test("only Diptych 1.2.1 and 1.2.2 shipped as Pairwise", () => {
  assert.equal(installerFile("Diptych", "1.2.0", "macos"), "Diptych-1.2.0.pkg");
  assert.equal(
    installerFile("Diptych", "1.2.1", "macos"),
    "Pairwise-1.2.1.pkg"
  );
  assert.equal(
    installerFile("Diptych", "1.2.2", "macos"),
    "Pairwise-1.2.2.pkg"
  );
  assert.equal(installerFile("Diptych", "1.2.3", "macos"), "Diptych-1.2.3.pkg");
});

const repo = STUDIO.repository;
const sha = "a".repeat(40);
const digest = "b".repeat(64);

const fixture = (
  slug: ProductSlug = "livecut-redux",
  version = "1.0.1"
): { row: MockRow; record: ReleaseManifestFixture } => {
  const stem = `${slug === "pole-field" ? "Pole-Field" : "Livecut-Redux"}-${version}`;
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
    await readWith(
      () => [
        { ...row, draft: true },
        { ...row, prerelease: true },
        { ...row, tag_name: "archive/livecut-redux/tags/v1.0.0" },
      ],
      readCatalog
    ),
    { errors: new Map(), releases: [] }
  );
});

void test("a new release cannot strand the old hundredth row behind a cached second page", async () => {
  const ordinary = fixture();
  const boundary = fixture("pole-field", "0.2.0");
  const newer = fixture("livecut-redux", "1.0.2");
  const cache = new Map<string, MockRow[]>();
  const rows = Array.from({ length: 99 }, () => ordinary.row);
  rows.push(boundary.row);
  const github = githubAnswering((url, request) => {
    if (!isApi(url)) {
      if (url.includes("pole-field")) {
        return boundary.record;
      }
      return url.includes("1.0.2") ? newer.record : ordinary.record;
    }
    if (pageOf(url) === "1") {
      return rows.slice(0, 100);
    }
    const key = JSON.stringify([url, ...request.headers]);
    const cached = cache.get(key) ?? rows.slice(100);
    cache.set(key, cached);
    return cached;
  });
  const products = async () => {
    const { releases } = await runWith(github.layer, readCatalog);
    return releases.map(({ product }) => product);
  };
  const both = ["livecut-redux", "pole-field"];
  assert.deepEqual(await products(), both);
  rows.unshift(newer.row);
  assert.deepEqual(await products(), both);
  assert.deepEqual(await products(), both);
  assert.equal(
    cache.size,
    2,
    "Only a moved boundary needs a different cache entry"
  );
});

void test("each product resolves to its highest public numeric version across pages", async () => {
  const older = fixture();
  const newer = fixture("livecut-redux", "1.0.10");
  const other = fixture("pole-field", "0.2.0");
  const rows = Array.from({ length: 100 }, () => older.row);
  const { releases: result } = await readWith((url) => {
    if (isApi(url) && pageOf(url) === "1") {
      return rows;
    }
    if (isApi(url) && pageOf(url) === "2") {
      return [newer.row, other.row];
    }
    if (url.includes("Pole-Field") || url.includes("pole-field")) {
      return other.record;
    }
    return newer.record;
  }, readCatalog);
  assert.deepEqual(
    result.map((entry) => entry.version),
    ["1.0.10", "0.2.0"]
  );
  assert.equal(result[0]?.downloads.length, 3);
});

void test("one plug-in reads only its newest manifest and keeps its first publication date", async () => {
  const first = fixture("pole-field", "1.0.0");
  first.row.published_at = "2024-01-01T12:00:00Z";
  const latest = fixture("pole-field", "2.0.0");
  const other = fixture();
  const reads: string[] = [];
  const { release, unavailable } = await readWith((url) => {
    if (url.includes("api.github.com")) {
      return [first.row, other.row, latest.row];
    }
    reads.push(url);
    return url.includes("pole-field") ? latest.record : other.record;
  }, readProductReleaseForPage("pole-field"));
  assert.deepEqual(reads, [
    `${repo}/releases/download/pole-field%2Fv2.0.0/release.json`,
  ]);
  assert.equal(unavailable, false);
  assert.equal(release?.firstDate, "2024-01-01");
  assert.equal(release?.version, "2.0.0");
});

void test("a missing release and an unreadable release give different checkout states", async () => {
  const { row } = fixture();
  const missingGithub = githubAnswering(() => [row]);
  const missing = await runWith(
    missingGithub.layer,
    readProductReleaseForPage("pole-field")
  );
  assert.deepEqual(missing, { release: undefined, unavailable: false });
  assert.equal(missingGithub.logs.length, 0);
  const brokenGithub = githubAnswering((url) =>
    url.includes("api.github.com") ? [row] : {}
  );
  const broken = await runWith(
    brokenGithub.layer,
    readProductReleaseForPage("livecut-redux")
  );
  assert.deepEqual(broken, { release: undefined, unavailable: true });
  assert.equal(missingGithub.logs.length + brokenGithub.logs.length, 1);
});

void test("a full twentieth page still has a next page", async () => {
  const { row, record } = fixture();
  const full = Array.from({ length: 100 }, () => ({ draft: true }));
  let pages = 0;
  const { releases } = await readWith((url) => {
    if (!url.includes("api.github.com")) {
      return record;
    }
    pages += 1;
    return pages <= 20 ? full : [row];
  }, readCatalog);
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
      const { releases, errors } = await readWith(
        (url) => (url.includes("api.github.com") ? [item.row] : item.record),
        readCatalog
      );
      assert.deepEqual(releases, []);
      assert.deepEqual([...errors.keys()], ["livecut-redux"]);
    })
  );
});

void test("release-list failures are reported for the whole catalogue", async () => {
  await assert.rejects(
    runWith(
      githubAnswering(() => {
        throw new Error("list fetch failed");
      }).layer,
      readCatalog.pipe(after("8 seconds"))
    ),
    (error) => /list fetch failed/u.test(causes(error))
  );
  await assert.rejects(
    readWith(() => ({}), readCatalog),
    (error) => /Expected a GitHub release list/u.test(causes(error))
  );
});

// A listed product whichever way lib/listing.ts is set, paid where paid plug-ins are listed.
const BROKEN = isProductSlug("cutline") ? "cutline" : "pole-field";

void test("one invalid factory manifest withholds only that product’s three download links", async () => {
  const records = factoryManifests;
  const manifests = new Map<string, unknown>();
  const rows: MockRow[] = records.map((record) => {
    const tag = `${record.product}/v${record.version}`;
    const base = `${repo}/releases/download/${encodeURIComponent(tag)}/`;
    manifests.set(`${base}release.json`, record);
    const assets: MockAsset[] = RELEASE_PLATFORMS.map(
      (os) => record.downloads[os]
    ).map(({ file, bytes, sha256 }) => ({
      browser_download_url: `${base}${file}`,
      digest: `sha256:${sha256}`,
      name: file,
      size: bytes,
    }));
    assets.push({
      browser_download_url: `${base}release.json`,
      name: "release.json",
    });
    return { assets, tag_name: tag, target_commitish: record.source };
  });
  const broken = records.find((record) => record.product === BROKEN);
  assert.ok(broken !== undefined);
  const brokenAt = `${repo}/releases/download/${encodeURIComponent(`${broken.product}/v${broken.version}`)}/release.json`;
  manifests.set(brokenAt, {
    ...broken,
    downloads: {
      ...broken.downloads,
      linux: { ...broken.downloads.linux, sha256: "0".repeat(64) },
    },
  });
  const { releases, errors } = await readWith(
    (url) =>
      url.startsWith("https://api.github.com/") ? rows : manifests.get(url),
    readCatalog
  );

  assert.deepEqual([...errors.keys()], [BROKEN]);
  const brokenError = errors.get(BROKEN);
  assert.ok(brokenError !== undefined);
  assert.match(brokenError.message, new RegExp(`${BROKEN}/v`, "u"));
  assert.deepEqual(
    releases.map((entry) => entry.product),
    PRODUCT_SLUGS.filter((slug) => slug !== BROKEN)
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

void test(
  "a paid installer left on a release must still match its record",
  PAID_ONLY,
  async () => {
    const records = factoryManifests;
    const record = records.find(
      ({ product }) => STUDIO.products[product].tier === "paid"
    );
    assert.ok(record !== undefined);
    const tag = `${record.product}/v${record.version}`;
    const base = `${repo}/releases/download/${encodeURIComponent(tag)}/`;
    const assets: MockAsset[] = RELEASE_PLATFORMS.map(
      (os) => record.downloads[os]
    ).map(({ file, bytes, sha256 }) => ({
      browser_download_url: `${base}${file}`,
      digest: `sha256:${sha256}`,
      name: file,
      size: bytes,
    }));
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
    const { releases, errors } = await readWith(
      (url) => (url.startsWith("https://api.github.com/") ? [row] : record),
      readCatalog
    );
    assert.deepEqual(releases, []);
    assert.deepEqual([...errors.keys()], [record.product]);
  }
);

void test(
  "a paid release without public installers still resolves from its record",
  PAID_ONLY,
  async () => {
    const records = factoryManifests;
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
    } = await readWith(
      (url) => (url.startsWith("https://api.github.com/") ? [row] : record),
      readCatalog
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
  }
);

void test("a free release still needs every installer on GitHub", async () => {
  const records = factoryManifests;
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
  const { releases, errors } = await readWith(
    (url) => (url.startsWith("https://api.github.com/") ? [row] : record),
    readCatalog
  );
  assert.deepEqual(releases, []);
  assert.deepEqual([...errors.keys()], [record.product]);
});

void test("the CI credential only accompanies release API requests", async () => {
  const { row, record } = fixture();
  const github = githubAnswering((url) => (isApi(url) ? [row] : record), {
    STUDIO_RELEASES_TOKEN: "test-token",
  });
  const {
    releases: [release],
  } = await runWith(github.layer, readCatalog);
  for (const { request } of github.calls) {
    const apiRequest = new URL(request.url).origin === "https://api.github.com";
    assert.equal(
      request.headers.get("authorization"),
      apiRequest ? "Bearer test-token" : null
    );
  }
  assert.ok(release !== undefined);
  assert.equal(release.downloads.length, 3);
});

void test("a transient API asset failure recovers and the CI snapshot serves the build without another download", async () => {
  const { row, record } = fixture();
  const manifest = row.assets.find(({ name }) => name === "release.json");
  assert.ok(manifest);
  manifest.id = 17;
  let downloads = 0;
  const github = githubAnswering(
    (url, request) => {
      if (url !== `${api}/releases/assets/17`) {
        return [row];
      }
      assert.equal(request.headers.get("accept"), "application/octet-stream");
      assert.equal(request.headers.get("authorization"), "Bearer test-token");
      downloads += 1;
      return downloads === 1 ? new Response(null, { status: 503 }) : record;
    },
    { STUDIO_RELEASES_TOKEN: "test-token" }
  );
  const catalog = await runWith(
    github.layer,
    readCatalog.pipe(after("1 second"))
  );
  assert.equal(downloads, 2);
  assert.equal(catalog.releases.length, 1);
  const build = githubAnswering(() => [row], {
    STUDIO_CI_MANIFESTS: JSON.stringify({ 17: JSON.stringify(record) }),
  });
  assert.deepEqual(await runWith(build.layer, readCatalog), catalog);
  assert.equal(build.calls.length, 1);
});

void test("a refused release.json stops CI with its tag and status while the page keeps its fallback", async () => {
  const { row } = fixture();
  const manifest = row.assets.find(({ name }) => name === "release.json");
  assert.ok(manifest);
  manifest.id = 42;
  const github = githubAnswering(
    (url) => (url.endsWith("/assets/42") ? rateLimited() : [row]),
    { STUDIO_RELEASES_TOKEN: "test-token" }
  );
  await assert.rejects(
    runWith(github.layer, readCiManifests),
    (error) =>
      causes(error).includes(row.tag_name) &&
      causes(error).includes("release.json") &&
      causes(error).includes("403")
  );
  const page = await runWith(github.layer, readReleasesForPage);
  assert.equal(page.errors.size, 1);
  assert.deepEqual(page.releases, []);
});

void test("Fetch drops the API credential on a cross-origin asset redirect", async (t) => {
  const { row, record } = fixture();
  const asset = row.assets.find(({ name }) => name === "release.json");
  assert.ok(asset);
  asset.id = 17;
  const arrivals: (string | undefined)[] = [];
  const listen = async (server: ReturnType<typeof createServer>) => {
    server.listen(0, "127.0.0.1");
    await once(server, "listening");
    t.after(() => {
      server.close();
    });
    const address = server.address();
    assert.ok(address !== null && typeof address !== "string");
    return `http://127.0.0.1:${address.port}`;
  };
  const destination = await listen(
    createServer((request, response) => {
      arrivals.push(request.headers.authorization);
      response.end(JSON.stringify(record));
    })
  );
  const origin = await listen(
    createServer((request, response) => {
      arrivals.push(request.headers.authorization);
      response.writeHead(302, { location: destination });
      response.end();
    })
  );
  const github = githubAnswering(
    async (url, request) =>
      url.endsWith("/assets/17")
        ? await fetch(origin, {
            headers: request.headers,
            redirect: request.redirect,
          })
        : [row],
    { STUDIO_RELEASES_TOKEN: "test-token" }
  );
  const catalog = await runWith(github.layer, readCatalog);
  assert.equal(catalog.releases.length, 1);
  assert.deepEqual(arrivals, ["Bearer test-token", undefined]);
});

const makeReleaseRow = (version: string, publishedAt: string) => {
  const slug = "pole-field" as const;
  const tag = `${slug}/v${version}`;
  const stem = `Pole-Field-${version}`;
  const prefix = `${STUDIO.repository}/releases/download/${encodeURIComponent(tag)}/`;
  const files = {
    linux: `${stem}-ubuntu-26.04-x86_64.tar.gz`,
    macos: `${stem}.pkg`,
    windows: `${stem}-windows-x64.exe`,
  };
  return {
    record: {
      downloads: {
        linux: { bytes: 4, file: files.linux, sha256: digest },
        macos: { bytes: 4, file: files.macos, sha256: digest },
        windows: { bytes: 4, file: files.windows, sha256: digest },
      },
      product: slug,
      source: sha,
      version,
    },
    row: {
      assets: [...Object.values(files), "release.json"].map((name) => ({
        browser_download_url: `${prefix}${name}`,
        digest: `sha256:${digest}`,
        name,
        size: 4,
      })),
      published_at: publishedAt,
      tag_name: tag,
      target_commitish: sha,
    },
  };
};

void test("readCatalog tracks firstDate from the earliest public release and date from the latest", async () => {
  const first = makeReleaseRow("1.0.0", "2026-09-14T10:00:00Z");
  const middle = makeReleaseRow("1.1.0", "2026-10-20T10:00:00Z");
  const latest = makeReleaseRow("2.1.3", "2026-12-06T08:00:00Z");
  const draftEarlier = {
    ...makeReleaseRow("0.9.0", "2026-01-01T00:00:00Z").row,
    draft: true,
  };
  const { releases } = await readWith((url) => {
    if (url.startsWith("https://api.github.com/")) {
      return [latest.row, draftEarlier, first.row, middle.row];
    }
    return latest.record;
  }, readCatalog);
  assert.equal(releases.length, 1);
  assert.equal(releases[0]?.version, "2.1.3");
  assert.equal(releases[0]?.firstDate, "2026-09-14");
  assert.equal(releases[0]?.date, "2026-12-06");
});

const renamed = (text: string): string =>
  text.replaceAll("Pole-Field", "Delaunay").replaceAll("pole-field", "tessera");

void test("a renamed product's releases under its former slug are still its own", async () => {
  const version = "1.1.1";
  const tag = `tessera/v${version}`;
  const { record, row } = makeReleaseRow(version, "2026-12-16T10:00:00Z");
  const old = {
    ...row,
    assets: row.assets.map((asset) => ({
      ...asset,
      browser_download_url: renamed(asset.browser_download_url),
      name: renamed(asset.name),
    })),
    tag_name: tag,
  };
  const { linux, macos, windows } = record.downloads;
  const oldRecord = {
    ...record,
    downloads: {
      linux: { ...linux, file: renamed(linux.file) },
      macos: { ...macos, file: renamed(macos.file) },
      windows: { ...windows, file: renamed(windows.file) },
    },
    product: "tessera",
  };
  const answer = (url: string) =>
    url.startsWith("https://api.github.com/") ? [old] : oldRecord;
  const listed = PRODUCT_SLUGS.includes("hba-g96");
  const { errors, releases } = await readWith(answer, readCatalog);
  assert.deepEqual([...errors], []);
  assert.deepEqual(
    releases.map((release) => [release.product, release.version]),
    listed ? [["hba-g96", version]] : []
  );
  assert.deepEqual(
    await readWith(answer, releasesInMonth("2026-12")),
    listed ? [{ slug: "hba-g96", version }] : []
  );
});

// Paid ones first where the site lists them.
const [FIRST, SECOND] = [
  ...PAID_SLUGS,
  ...PRODUCT_SLUGS.filter((slug) => !PAID_SLUGS.includes(slug)),
];

const listedRow = (
  tag: string,
  published: string,
  extra: Record<string, unknown> = {}
) => ({
  draft: false,
  prerelease: false,
  published_at: published,
  tag_name: tag,
  ...extra,
});

void test("the month's releases are read from GitHub: listed, free ones included, published that month, not drafts, pre-releases or unlisted ones", async () => {
  const free = PRODUCT_SLUGS.find(
    (slug) => !PAID_SLUGS.includes(slug) && slug !== FIRST && slug !== SECOND
  );
  const pages: unknown[][] = [
    [
      ...Array.from({ length: 96 }, () =>
        listedRow(`${FIRST}/v0.0.1`, "2026-10-02T00:00:00Z")
      ),
      listedRow(`${FIRST}/v1.2.0`, "2026-11-30T23:00:00Z"),
      listedRow(`${free}/v1.0.0`, "2026-11-03T00:00:00Z"),
      listedRow(`${FIRST}/v1.3.0`, "2026-11-04T00:00:00Z", { draft: true }),
      listedRow(`${FIRST}/v1.4.0`, "2026-11-04T00:00:00Z", {
        prerelease: true,
      }),
    ],
    [
      listedRow(`${SECOND}/v0.2.0`, "2026-11-01T00:00:00Z"),
      listedRow("nonsense", "2026-11-01T00:00:00Z"),
      ...RELEASED_SLUGS.filter((slug) => !PRODUCT_SLUGS.includes(slug)).map(
        (slug) => listedRow(`${slug}/v1.0.0`, "2026-11-02T00:00:00Z")
      ),
      ...ARCHIVE.map(({ finalRelease }) =>
        listedRow(finalRelease, "2026-11-02T00:00:00Z")
      ),
    ],
  ];
  const urls: string[] = [];
  const found = await readWith((url) => {
    urls.push(url);
    return pages[urls.length - 1] ?? [];
  }, releasesInMonth("2026-11"));
  assert.equal(urls.length, 2);
  assert.deepEqual(found, [
    { slug: FIRST, version: "1.2.0" },
    { slug: free, version: "1.0.0" },
    { slug: SECOND, version: "0.2.0" },
  ]);
});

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
  const reader = (url: string) =>
    url.includes("api.github.com")
      ? rows
      : releaseOf("pole-field", "Pole Field", "1.0.0").record;
  const listed = await readWith(reader, readCatalog);
  assert.deepEqual(
    listed.releases.map(({ product }) => product),
    ["pole-field"],
    "readCatalog in server/releases.ts reads only the releases of products the site lists"
  );
  const experiments = await readWith(reader, readExperiments);
  assert.deepEqual(
    experiments.releases.map(({ product }) => product),
    [],
    "readExperiments in server/releases.ts reads only experiments' releases"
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
  const readerFor = (rowAt: unknown) => (url: string) => {
    asked.push(url);
    return url.startsWith("https://api.github.com/") ? rowAt : record;
  };
  const whole = await readWith(readerFor(row), readFinalRelease(ARCHIVED));
  assert.ok(
    asked.some((url) =>
      url.endsWith("/releases/tags/archive/retired-thing/v2.2.2")
    ),
    "readFinalRelease in server/releases.ts reads archive/<finalRelease>, the release factory/release/archive.py free publishes"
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
    readWith(readerFor(recordOnly), readFinalRelease(ARCHIVED)),
    "a free release holds every installer: one without them is not offered"
  );

  const [first, ...rest] = row.assets;
  assert.ok(first !== undefined);
  const tampered = {
    ...row,
    assets: [{ ...first, digest: `sha256:${"0".repeat(64)}` }, ...rest],
  };
  await assert.rejects(
    readWith(readerFor(tampered), readFinalRelease(ARCHIVED))
  );
  await assert.rejects(
    readWith(readerFor({ ...row, draft: true }), readFinalRelease(ARCHIVED))
  );
  await assert.rejects(
    readWith(
      readerFor({ ...row, tag_name: "retired-thing/v2.2.2" }),
      readFinalRelease(ARCHIVED)
    ),
    "the final release itself is not the free one"
  );
});

const rateLimited = () =>
  Response.json(
    {
      documentation_url:
        "https://docs.github.com/rest/overview/resources-in-the-rest-api#rate-limiting",
      message: "API rate limit exceeded for 203.0.113.7.",
    },
    {
      headers: {
        "x-ratelimit-remaining": "0",
        "x-ratelimit-reset": "1765670400",
      },
      status: 403,
    }
  );

void test("readExperimentsForPage offers each experiment's newest release and nothing the catalogue lists", async () => {
  const experiments = EXPERIMENTS.map(({ name, slug }) =>
    releaseOf(slug, name, "0.1.0")
  );
  const listed = releaseOf("pole-field", "Pole Field", "1.0.0");
  const records = new Map(
    [...experiments, listed].map(({ record, row }) => [
      row.assets.find(({ name }) => name === "release.json")
        ?.browser_download_url,
      record,
    ])
  );
  const github = githubAnswering((url) =>
    isApi(url)
      ? [...experiments.map(({ row }) => row), listed.row]
      : records.get(url)
  );
  const page = await runWith(github.layer, readExperimentsForPage);
  assert.deepEqual(
    page.releases.map(({ product }) => product),
    EXPERIMENTS.map(({ slug }) => slug)
  );
  assert.deepEqual([...page.errors.keys()], []);
  assert.equal(page.unavailable, false);
  assert.equal(github.logs.length, 0);

  const down = githubAnswering(rateLimited);
  assert.deepEqual(await runWith(down.layer, readExperimentsForPage), {
    errors: new Map(),
    releases: [],
    unavailable: true,
  });
  assert.equal(down.logs.length, 1);
});

void test("readFinalReleasesForPage gives each archived product its free release, or null where it can't be read, logged once", async () => {
  const { record, row } = releaseOf(
    "retired-thing",
    "Retired Thing",
    "2.2.2",
    "archive/retired-thing/v2.2.2"
  );
  const [archived] = ARCHIVE;
  assert.ok(archived !== undefined);
  const github = githubAnswering((url) => {
    if (url.endsWith("/releases/tags/archive/retired-thing/v2.2.2")) {
      return { ...row, target_commitish: "main" };
    }
    return isApi(url) ? undefined : record;
  });
  const [free, missing] = await runWith(
    github.layer,
    readFinalReleasesForPage([ARCHIVED, archived])
  );
  assert.equal(free?.product, "retired-thing");
  assert.equal(free?.version, "2.2.2");
  assert.equal(free?.downloads.length, 3);
  assert.equal(missing, null);
  assert.equal(github.logs.length, 1);
  assert.equal(github.logs[0]?.level, "Error");
  assert.match(
    github.logs[0]?.text ?? "",
    new RegExp(`archive/${archived.finalRelease}.*404`, "su")
  );
});

void test("a row that can't be read is passed over when it names no release, and flags its product when it does, as the page always has", async () => {
  const listed = fixture();
  const older = fixture("pole-field", "1.0.0");
  const unreadable = {
    ...fixture("pole-field", "2.0.0").row,
    assets: "not a list",
  };
  const github = githubAnswering((url) =>
    isApi(url)
      ? [
          null,
          42,
          "livecut-redux/v9.0.0",
          [],
          {},
          { tag_name: 7 },
          { assets: listed.row.assets, draft: false },
          older.row,
          unreadable,
          listed.row,
        ]
      : listed.record
  );
  const page = await runWith(github.layer, readReleasesForPage);
  assert.deepEqual(
    page.releases.map(({ product, version }) => `${product}/v${version}`),
    ["livecut-redux/v1.0.1"]
  );
  assert.deepEqual([...page.errors.keys()], ["pole-field"]);
  assert.match(
    page.errors.get("pole-field")?.message ?? "",
    /pole-field\/v2\.0\.0/u,
    "the newest pole-field row is flagged, not passed over for 1.0.0"
  );
  assert.equal(page.unavailable, false);
  assert.equal(github.logs.length, 1);
});

void test("GitHub answering 403 for its rate limit is asked once, and every page says its release status is unavailable", async () => {
  const github = githubAnswering(rateLimited);
  assert.deepEqual(await runWith(github.layer, readReleasesForPage), {
    errors: new Map(),
    releases: [],
    unavailable: true,
  });
  assert.equal(github.calls.length, 1, "a rate limit is not a retry");
  assert.equal(github.logs.length, 1);
  assert.equal(github.logs[0]?.level, "Error");
  assert.match(github.logs[0]?.text ?? "", /403/u);
  assert.deepEqual(
    await runWith(
      githubAnswering(rateLimited).layer,
      readProductReleaseForPage("pole-field")
    ),
    { release: undefined, unavailable: true }
  );
  assert.deepEqual(
    await runWith(
      githubAnswering(rateLimited).layer,
      readFinalReleasesForPage(ARCHIVE)
    ),
    ARCHIVE.map(() => null)
  );
  await assert.rejects(
    runWith(githubAnswering(rateLimited).layer, releasesInMonth("2026-11")),
    (error) => /403/u.test(causes(error)),
    "the monthly route answers 502 with GitHub's own reason"
  );
});

void test("live Vercel ISR fails revalidation on a GitHub 403 so the cached page stays, while next build degrades cleanly", async () => {
  const liveVercel = githubAnswering(rateLimited, { VERCEL: "1" });
  await assert.rejects(
    runWith(liveVercel.layer, readReleasesForPage),
    (error) => /403/u.test(causes(error)),
    "live Vercel ISR must fail on 403 rather than overwriting a cached page with unavailable"
  );
  assert.ok(
    liveVercel.logs.some((entry) =>
      entry.text.includes("keeping cached snapshot")
    )
  );
  await assert.rejects(
    runWith(
      githubAnswering(rateLimited, { VERCEL: "1" }).layer,
      readProductReleaseForPage("pole-field")
    ),
    (error) => /403/u.test(causes(error))
  );

  const vercelBuild = githubAnswering(rateLimited, {
    NEXT_PHASE: "phase-production-build",
    VERCEL: "1",
  });
  assert.deepEqual(await runWith(vercelBuild.layer, readReleasesForPage), {
    errors: new Map(),
    releases: [],
    unavailable: true,
  });
});

void test("live Vercel ISR keeps the cached /archive when GitHub can't be read, and a 404 still means no free release yet", async () => {
  const live = { VERCEL: "1" };
  const limited = githubAnswering(rateLimited, live);
  await assert.rejects(
    runWith(limited.layer, readFinalReleasesForPage(ARCHIVE)),
    (error) => /403/u.test(causes(error)),
    "a page without its downloads must not replace the cached one"
  );
  assert.ok(
    limited.logs.some((entry) => entry.text.includes("keeping cached snapshot"))
  );

  const { record, row } = releaseOf(
    "retired-thing",
    "Retired Thing",
    "2.2.2",
    "archive/retired-thing/v2.2.2"
  );
  const [archived] = ARCHIVE;
  assert.ok(archived !== undefined);
  const github = githubAnswering((url) => {
    if (url.endsWith("/releases/tags/archive/retired-thing/v2.2.2")) {
      return { ...row, target_commitish: "main" };
    }
    return isApi(url) ? undefined : record;
  }, live);
  const [free, missing] = await runWith(
    github.layer,
    readFinalReleasesForPage([ARCHIVED, archived])
  );
  assert.equal(free?.version, "2.2.2");
  assert.equal(missing, null);

  // The release is there, but the file host behind it is down.
  const halfDown = githubAnswering(
    (url) =>
      isApi(url)
        ? { ...row, target_commitish: "main" }
        : new Response("Unavailable", { status: 503 }),
    live
  );
  await assert.rejects(
    runWith(
      halfDown.layer,
      readFinalReleasesForPage([ARCHIVED]).pipe(after("8 seconds"))
    ),
    (error) => /503/u.test(causes(error))
  );
});

void test("live Vercel ISR keeps a product's cached page when its release.json can't be fetched, and only that page", async () => {
  const live = { VERCEL: "1" };
  const { record, row } = fixture("pole-field", "1.0.0");
  const answers: Record<string, Parameters<typeof githubAnswering>[0]> = {
    "answers 503": (url) =>
      isApi(url) ? [row] : new Response("Unavailable", { status: 503 }),
    stalls: async (url, { signal }) => {
      if (isApi(url)) {
        return [row];
      }
      await once(signal, "abort");
      throw signal.reason;
    },
  };
  await Promise.all(
    Object.entries(answers).map(async ([name, answer]) => {
      const github = githubAnswering(answer, live);
      await assert.rejects(
        runWith(
          github.layer,
          readProductReleaseForPage("pole-field").pipe(after("8 seconds"))
        ),
        (error) => causes(error).includes("GithubError"),
        name
      );
      assert.ok(
        github.logs.some((entry) =>
          entry.text.includes("keeping cached snapshot")
        ),
        name
      );
      // Every product is on the home page: one product's file holds back none of the others.
      const home = await runWith(
        githubAnswering(answer, live).layer,
        readReleasesForPage.pipe(after("8 seconds"))
      );
      assert.equal(home.unavailable, false, name);
      assert.deepEqual([...home.errors.keys()], ["pole-field"], name);
    })
  );

  // A record GitHub does serve, but that says something else, is the release's own fault.
  const invalid = githubAnswering(
    (url) => (isApi(url) ? [row] : { ...record, version: "9.9.9" }),
    live
  );
  assert.deepEqual(
    await runWith(invalid.layer, readProductReleaseForPage("pole-field")),
    { release: undefined, unavailable: true }
  );
  const gone = githubAnswering((url) => (isApi(url) ? [row] : undefined), live);
  assert.deepEqual(
    await runWith(gone.layer, readProductReleaseForPage("pole-field")),
    { release: undefined, unavailable: true }
  );
});

void test("a record that names no installer for a platform withholds only its product, and says which", async () => {
  const broken = fixture();
  const sound = fixture("pole-field", "1.0.0");
  const { windows: _windows, ...twoPlatforms } = broken.record.downloads;
  const github = githubAnswering((url) => {
    if (isApi(url)) {
      return [broken.row, sound.row];
    }
    return url.includes("pole-field")
      ? sound.record
      : { ...broken.record, downloads: twoPlatforms };
  });
  const page = await runWith(github.layer, readReleasesForPage);
  assert.deepEqual(
    page.releases.map(({ product }) => product),
    ["pole-field"]
  );
  assert.deepEqual([...page.errors.keys()], ["livecut-redux"]);
  assert.equal(github.logs.length, 1);
  assert.match(github.logs[0]?.text ?? "", /livecut-redux\/v1\.0\.1/u);
  assert.match(github.logs[0]?.text ?? "", /windows/u);
});

void test("two pages of releases are read in turn, a hundred to a page, and the short one is the last", async () => {
  const first = fixture("pole-field", "1.0.0");
  first.row.published_at = "2025-03-01T00:00:00Z";
  const latest = fixture("pole-field", "1.1.0");
  const github = githubAnswering((url) => {
    if (!isApi(url)) {
      return latest.record;
    }
    return pageOf(url) === "1"
      ? [...Array.from({ length: 99 }, () => fixture().row), first.row]
      : [latest.row];
  });
  const { release, unavailable } = await runWith(
    github.layer,
    readProductReleaseForPage("pole-field")
  );
  assert.equal(unavailable, false);
  assert.equal(release?.version, "1.1.0");
  assert.equal(release?.firstDate, "2025-03-01");
  assert.deepEqual(
    github.calls
      .map(({ request }) => new URL(request.url))
      .filter(({ origin }) => origin === "https://api.github.com")
      .map(({ pathname, searchParams }) => [
        pathname,
        Object.fromEntries(searchParams),
      ]),
    [
      [new URL(`${api}/releases`).pathname, { page: "1", per_page: "100" }],
      [new URL(`${api}/releases`).pathname, { page: "2", per_page: "100" }],
    ]
  );
});

void test("Next keeps the release list a minute and a release's files a day, and only the API sees the token", async () => {
  const { record, row } = fixture();
  const github = githubAnswering((url) => (isApi(url) ? [row] : record), {
    STUDIO_RELEASES_TOKEN: "test-token",
  });
  await runWith(github.layer, readCatalog);
  assert.deepEqual(
    github.calls.map(({ init, request }) => [
      new URL(request.url).origin,
      (init as { next?: unknown }).next,
      request.headers.get("authorization"),
      request.headers.get("user-agent"),
      request.headers.get("traceparent") ?? request.headers.get("b3"),
    ]),
    [
      [
        "https://api.github.com",
        { revalidate: 60 },
        "Bearer test-token",
        "human-being-audio-catalogue",
        null,
      ],
      [
        "https://github.com",
        { revalidate: 86_400 },
        null,
        "human-being-audio-catalogue",
        null,
      ],
    ]
  );
});

void test("a release's file that never arrives is given up within the page's 8 seconds, and costs only its product", async () => {
  const stalled = fixture();
  const sound = fixture("pole-field", "1.0.0");
  const github = githubAnswering(async (url, { signal }) => {
    if (isApi(url)) {
      return [stalled.row, sound.row];
    }
    if (url.includes("pole-field")) {
      return sound.record;
    }
    // GitHub's file host never answers: the read ends when the site gives up on it, as fetch
    // ends one.
    await once(signal, "abort");
    throw signal.reason;
  });
  const page = await runWith(
    github.layer,
    readReleasesForPage.pipe(after("8 seconds"))
  );
  assert.deepEqual(
    page.releases.map(({ product }) => product),
    ["pole-field"]
  );
  assert.deepEqual([...page.errors.keys()], ["livecut-redux"]);
  assert.equal(page.unavailable, false);
});

void test("an installer whose URL can't be decoded withholds only its product, as one that points elsewhere does", async () => {
  const broken = fixture();
  const sound = fixture("pole-field", "1.0.0");
  const [first] = broken.row.assets;
  assert.ok(first !== undefined);
  first.browser_download_url = `${first.browser_download_url}%E0%A4%A`;
  const github = githubAnswering((url) => {
    if (isApi(url)) {
      return [broken.row, sound.row];
    }
    return url.includes("pole-field") ? sound.record : broken.record;
  });
  const page = await runWith(github.layer, readReleasesForPage);
  assert.deepEqual(
    page.releases.map(({ product }) => product),
    ["pole-field"]
  );
  assert.deepEqual([...page.errors.keys()], ["livecut-redux"]);
  assert.equal(page.unavailable, false);
});

void test("readProductReleaseHistory collects stable and prerelease publish dates, skips drafts, and leaves stable downloads unchanged", async () => {
  const rows: MockRow[] = [
    {
      assets: [],
      published_at: "2026-12-15T04:00:00Z",
      tag_name: "cutline/v4.0.1",
      target_commitish: "aaaa",
    },
    {
      assets: [],
      prerelease: true,
      published_at: "2026-10-01T12:00:00Z",
      tag_name: "cutline/v1.0.0-beta.1",
      target_commitish: "bbbb",
    },
    {
      assets: [],
      draft: true,
      published_at: "2026-12-16T00:00:00Z",
      tag_name: "cutline/v4.0.2",
      target_commitish: "dddd",
    },
    {
      assets: [],
      published_at: "2026-12-14T00:00:00Z",
      tag_name: "tract-form/v4.1.2",
      target_commitish: "cccc",
    },
  ];
  const history = await readWith(
    (url) => (isApi(url) && pageOf(url) === "1" ? rows : []),
    readProductReleaseHistory("cutline")
  );
  assert.deepEqual(history.get("4.0.1"), {
    date: "2026-12-15",
    url: `${STUDIO.repository}/releases/tag/cutline/v4.0.1`,
  });
  assert.deepEqual(history.get("1.0.0-beta.1"), {
    date: "2026-10-01",
    url: `${STUDIO.repository}/releases/tag/cutline/v1.0.0-beta.1`,
  });
  assert.equal(history.has("4.0.2"), false);
  assert.equal(history.has("4.1.2"), false);

  // A moved product's releases keep the tags they were made with.
  const [moved] = Object.entries(formerNames).flatMap(([slug, records]) =>
    isProductSlug(slug)
      ? records
          .filter((former) => former.slug !== slug)
          .map((former) => ({ former: former.slug, slug }))
      : []
  );
  assert.ok(moved !== undefined, "no listed product has been moved");
  const tag = `${moved.former}/v2.0.3-rc.1`;
  const before: MockRow = {
    assets: [],
    prerelease: true,
    published_at: "2026-12-18T00:00:00Z",
    tag_name: tag,
    target_commitish: "eeee",
  };
  const kept = await readWith(
    (url) => (isApi(url) && pageOf(url) === "1" ? [before, ...rows] : []),
    readProductReleaseHistory(moved.slug)
  );
  assert.deepEqual(
    [...kept],
    [
      [
        "2.0.3-rc.1",
        {
          date: "2026-12-18",
          url: `${STUDIO.repository}/releases/tag/${tag}`,
        },
      ],
    ]
  );

  // Stable download feed still excludes prereleases and drafts.
  const stableOnly = fixture("livecut-redux", "2.3.4");
  const beta = fixture("livecut-redux", "9.0.0-beta.1");
  beta.row.prerelease = true;
  const catalog = await readWith((url) => {
    if (isApi(url)) {
      return pageOf(url) === "1" ? [beta.row, stableOnly.row] : [];
    }
    return url.includes("9.0.0-beta.1") ? beta.record : stableOnly.record;
  }, readCatalog);
  assert.deepEqual(
    catalog.releases.map(({ product, version }) => `${product}@${version}`),
    ["livecut-redux@2.3.4"]
  );

  const degraded = await readWith(
    () => new Response("Unavailable", { status: 503 }),
    readProductReleaseHistory("cutline").pipe(after("8 seconds"))
  );
  assert.equal(degraded.size, 0);
});
