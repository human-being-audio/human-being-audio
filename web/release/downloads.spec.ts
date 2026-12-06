import { execFileSync } from "node:child_process";
import { createHash } from "node:crypto";
import { createReadStream } from "node:fs";
import { readFile, stat } from "node:fs/promises";
import path from "node:path";
import { pipeline } from "node:stream/promises";

import { expect, test } from "@playwright/test";

import studio from "../../studio.json" with { type: "json" };
import { isProductSlug, PLATFORMS } from "../lib/catalog.ts";
import type { Platform, ProductSlug } from "../lib/catalog.ts";

interface ReleaseAssetRecord {
  file: string;
  bytes: number;
  sha256: string;
}

interface ReleaseManifestRecord {
  product: ProductSlug;
  version: string;
  source: string;
  downloads: Record<Platform, ReleaseAssetRecord>;
}

const isRecord = (value: unknown): value is Record<string, unknown> =>
  typeof value === "object" && value !== null;

const parseAsset = (value: unknown): ReleaseAssetRecord => {
  if (
    !isRecord(value) ||
    typeof value.file !== "string" ||
    typeof value.bytes !== "number" ||
    typeof value.sha256 !== "string"
  ) {
    throw new Error("Invalid release asset record");
  }
  return { bytes: value.bytes, file: value.file, sha256: value.sha256 };
};

const parseManifest = (text: string): ReleaseManifestRecord => {
  const parsed: unknown = JSON.parse(text);
  if (
    !isRecord(parsed) ||
    typeof parsed.product !== "string" ||
    !isProductSlug(parsed.product) ||
    typeof parsed.version !== "string" ||
    typeof parsed.source !== "string" ||
    !isRecord(parsed.downloads)
  ) {
    throw new Error("Invalid release.json manifest");
  }
  return {
    downloads: {
      linux: parseAsset(parsed.downloads.linux),
      macos: parseAsset(parsed.downloads.macos),
      windows: parseAsset(parsed.downloads.windows),
    },
    product: parsed.product,
    source: parsed.source,
    version: parsed.version,
  };
};

const parseReleaseView = (
  text: string
): { isImmutable: boolean; targetCommitish: string } => {
  const parsed: unknown = JSON.parse(text);
  if (
    !isRecord(parsed) ||
    typeof parsed.isImmutable !== "boolean" ||
    typeof parsed.targetCommitish !== "string"
  ) {
    throw new Error("Unexpected gh release view response");
  }
  return {
    isImmutable: parsed.isImmutable,
    targetCommitish: parsed.targetCommitish,
  };
};

const parseAssetNames = (text: string): string[] => {
  const parsed: unknown = JSON.parse(text);
  if (!isRecord(parsed) || !Array.isArray(parsed.assets)) {
    return [];
  }
  const names: string[] = [];
  for (const item of parsed.assets) {
    if (isRecord(item) && typeof item.name === "string") {
      names.push(item.name);
    }
  }
  return names;
};

// The button labels the catalogue renders, in its order.
const platforms: readonly (readonly [Platform, string])[] = [
  ["macos", PLATFORMS.macos],
  ["windows", PLATFORMS.windows],
  ["linux", PLATFORMS.linux],
];
const tag = process.env.RELEASE_TAG ?? "";
const repo = new URL(studio.repository).pathname.slice(1);
const state: { record: ReleaseManifestRecord | null } = { record: null };

const ghRelease = (...args: string[]): string =>
  execFileSync("gh", ["release", ...args, "--repo", repo], {
    encoding: "utf-8",
  });

const TAG_PATTERN =
  /^(?<product>[a-z0-9][a-z0-9-]*)\/v(?<version>\d+\.\d+\.\d+)$/u;

test.beforeAll(async () => {
  const info = test.info();
  const match = TAG_PATTERN.exec(tag);
  const product = match?.groups?.product;
  const version = match?.groups?.version;
  if (
    product === undefined ||
    version === undefined ||
    !isProductSlug(product)
  ) {
    throw new Error(
      "Expected a studio product release tag, for example pole-field/v0.1.0"
    );
  }
  const release = parseReleaseView(
    ghRelease("view", tag, "--json", "isImmutable,targetCommitish")
  );
  expect(release.isImmutable, `GitHub release ${tag} must be immutable`).toBe(
    true
  );

  const manifest = info.outputPath("release.json");
  ghRelease(
    "download",
    tag,
    "--pattern",
    "release.json",
    "--dir",
    path.dirname(manifest)
  );
  ghRelease("verify-asset", tag, manifest);
  const loaded = parseManifest(await readFile(manifest, "utf-8"));
  state.record = loaded;
  expect(loaded).toMatchObject({
    product,
    source: release.targetCommitish,
    version,
  });
  expect(Object.keys(loaded.downloads).toSorted()).toEqual(
    platforms.map(([os]) => os).toSorted()
  );
});

for (const [os, label] of platforms) {
  test(`live ${label} button delivers the immutable release asset, or the store sells it`, async ({
    page,
  }, info) => {
    test.setTimeout(5 * 60_000);
    if (state.record === null) {
      throw new Error("Release manifest was not loaded in beforeAll");
    }
    const { product, version, downloads } = state.record;
    const site = new URL(`/plugins/${product}`, studio.website).href;
    // The plug-in page's offer: its heading, Buy and download links.
    const card = page.locator("#offer");
    const settings = studio.products[product];
    const verb = settings.tier === "paid" ? "Get" : "Download";
    const heading = card.getByRole("heading", {
      exact: true,
      name: `${verb} ${settings.name} ${version}`,
    });
    // The public page and release feed each revalidate every 60 seconds.
    await expect
      .poll(
        async () => {
          const response =
            page.url() === site
              ? await page.reload({ waitUntil: "domcontentloaded" })
              : await page.goto(site, { waitUntil: "domcontentloaded" });
          expect(response?.status(), site).toBe(200);
          return await heading.isVisible();
        },
        {
          intervals: [10_000],
          message: `Waiting for ${tag} on ${site}`,
          timeout: 180_000,
        }
      )
      .toBe(true);

    const { file, bytes, sha256 } = downloads[os];
    expect(path.basename(file)).toBe(file);
    // publish.yml takes a paid product's installers off the release only when
    // it delivered them to the production store; with the sandbox store they stay public, and so
    // does the site's link, because that deployment doesn't sell the product.
    const assets = parseAssetNames(ghRelease("view", tag, "--json", "assets"));
    const sold =
      settings.tier === "paid" &&
      studio.store.storePlatforms.includes(os) &&
      !assets.includes(file);
    if (sold) {
      // Sold, not published: no public link and no public asset, and the card's Buy link opens
      // the store's checkout for this product.
      await expect(
        card.getByRole("link", { exact: true, name: label })
      ).toHaveCount(0);
      const buy = card.getByRole("link", {
        name: /^Buy for macOS, Windows and Linux/u,
      });
      await expect(buy).toHaveCount(1);
      expect(await buy.getAttribute("href")).toBe(
        `/api/checkout?item=${product}`
      );
      // Each Buy request opens a checkout, so crawlers must not follow it.
      expect(await buy.getAttribute("rel")).toBe("nofollow");
      console.log(
        `${label}: ${file} is sold through the store and absent from the public release`
      );
      return;
    }
    const button = card.getByRole("link", { exact: true, name: label });
    await expect(button).toHaveCount(1);
    const href = await button.getAttribute("href");
    expect(decodeURIComponent(href ?? "")).toBe(
      `${studio.repository}/releases/download/${tag}/${file}`
    );

    const [download] = await Promise.all([
      page.waitForEvent("download", { timeout: 30_000 }),
      button.click(),
    ]);
    expect(download.suggestedFilename()).toBe(file);
    const saved = info.outputPath(file);
    await download.saveAs(saved);
    const savedStat = await stat(saved);
    expect(savedStat.size).toBe(bytes);
    const digest = createHash("sha256");
    await pipeline(createReadStream(saved), digest);
    expect(digest.digest("hex")).toBe(sha256);
    ghRelease("verify-asset", tag, saved);
    console.log(
      `${label}: ${file} (${bytes} bytes, verified SHA-256 ${sha256})`
    );
  });
}
