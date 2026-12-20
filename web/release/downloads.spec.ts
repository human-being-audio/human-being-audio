import { execFileSync } from "node:child_process";
import { createHash } from "node:crypto";
import { createReadStream } from "node:fs";
import { readFile, stat } from "node:fs/promises";
import path from "node:path";
import { pipeline } from "node:stream/promises";

import { expect, test } from "@playwright/test";
import type { APIRequestContext } from "@playwright/test";
import { Schema } from "effect";

import studio from "../../studio.json" with { type: "json" };
import { isProductSlug, PLATFORMS, PRODUCT_SLUGS } from "../lib/catalog.ts";
import type { Platform, ProductSlug } from "../lib/catalog.ts";
import { OPT_IN_FIELD } from "../lib/email-list.ts";
import { pluginPath } from "../lib/structured-data.ts";
import { ReleaseManifest } from "../server/release-manifest.ts";

// release.json as the site reads it, from a release of a product the site lists.
const Manifest = Schema.fromJsonString(
  Schema.Struct({
    ...ReleaseManifest.fields,
    product: Schema.Literals(PRODUCT_SLUGS),
  })
);

const ReleaseView = Schema.fromJsonString(
  Schema.Struct({ isImmutable: Schema.Boolean, targetCommitish: Schema.String })
);

const ReleaseAssets = Schema.fromJsonString(
  Schema.Struct({
    assets: Schema.Array(Schema.Struct({ name: Schema.String })),
  })
);

const StoreStatus = Schema.Struct({
  items: Schema.Record(
    Schema.String,
    Schema.Struct({
      configured: Schema.Boolean,
      product: Schema.NullOr(
        Schema.Struct({
          benefits: Schema.Array(Schema.String),
          checkout_fields: Schema.optional(
            Schema.Array(
              Schema.Struct({
                required: Schema.Boolean,
                slug: Schema.String,
                type: Schema.String,
              })
            )
          ),
          is_archived: Schema.Boolean,
          is_recurring: Schema.Boolean,
          name: Schema.optional(Schema.String),
          prices: Schema.Array(
            Schema.Struct({
              amount_type: Schema.String,
              is_archived: Schema.Boolean,
              price_amount: Schema.Finite,
              price_currency: Schema.String,
            })
          ),
        })
      ),
    })
  ),
  polar: Schema.NullOr(Schema.Int),
  server: Schema.Literals(["production", "sandbox"]),
  token: Schema.Boolean,
});

// The button labels the catalogue renders, in its order.
const platforms: readonly (readonly [Platform, string])[] = [
  ["macos", PLATFORMS.macos],
  ["windows", PLATFORMS.windows],
  ["linux", PLATFORMS.linux],
];
const tag = process.env.RELEASE_TAG ?? "";
const repo = new URL(studio.repository).pathname.slice(1);
const state: {
  record: typeof Manifest.Type | null;
  storeVerified: boolean;
} = { record: null, storeVerified: false };

const verifyStoreCanSell = async (
  request: APIRequestContext,
  product: ProductSlug
): Promise<void> => {
  const settings = studio.products[product];
  const expectedPrice =
    "price" in settings && typeof settings.price === "number"
      ? settings.price * 100
      : null;
  const currency = studio.store.currency.toUpperCase();
  const statusUrl = new URL("/api/store", studio.website).href;
  // /api/store caches Polar's answer for 60 seconds; poll up to 90 seconds so a fresh deployment or
  // store update is never rejected by a warm edge entry.
  await expect
    .poll(
      async (): Promise<string | null> => {
        const response = await request.get(statusUrl, {
          headers: { Accept: "application/json" },
        });
        if (response.status() !== 200) {
          return `${statusUrl} answered ${response.status()}`;
        }
        const report = Schema.decodeUnknownSync(StoreStatus)(
          await response.json()
        );
        if (report.server !== "production") {
          return `${statusUrl} reports server=${report.server}, expected production`;
        }
        if (!report.token || report.polar !== 200) {
          return `${statusUrl} reports token=${report.token}, polar=${report.polar}`;
        }
        const item = report.items[product];
        if (item === undefined || !item.configured || item.product === null) {
          return `${settings.name} (${product}) is not configured and live in ${statusUrl}`;
        }
        const live = item.product;
        if (live.is_archived || live.is_recurring) {
          return `${settings.name} is archived=${live.is_archived}, recurring=${live.is_recurring} in Polar`;
        }
        const activePrices = live.prices.filter(
          (price) =>
            !price.is_archived &&
            price.price_currency.toUpperCase() === currency
        );
        const matchingPrice =
          expectedPrice !== null &&
          activePrices.length > 0 &&
          activePrices.every(
            (price) =>
              price.amount_type === "fixed" &&
              price.price_amount === expectedPrice
          );
        if (!matchingPrice) {
          return `${settings.name} has no matching fixed ${currency} price in Polar`;
        }
        if (live.benefits.length === 0) {
          return `${settings.name} grants no download benefit in Polar`;
        }
        const optIn = live.checkout_fields?.find(
          (field) => field.slug === OPT_IN_FIELD
        );
        if (
          optIn === undefined ||
          optIn.type !== "checkbox" ||
          optIn.required
        ) {
          return `${settings.name} does not offer an optional ${OPT_IN_FIELD} checkbox at checkout`;
        }
        if (live.name !== undefined && live.name !== settings.name) {
          return `${settings.name} is named "${live.name}" in Polar instead of "${settings.name}"`;
        }
        return null;
      },
      {
        intervals: [10_000],
        message: `Waiting for ${settings.name} to be sellable in ${statusUrl}`,
        timeout: 90_000,
      }
    )
    .toBeNull();
};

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
  const release = Schema.decodeSync(ReleaseView)(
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
  const loaded = Schema.decodeSync(Manifest)(await readFile(manifest, "utf-8"));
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
    request,
  }, info) => {
    test.setTimeout(5 * 60_000);
    if (state.record === null) {
      throw new Error("Release manifest was not loaded in beforeAll");
    }
    const { product, version, downloads } = state.record;
    const site = new URL(pluginPath(product), studio.website).href;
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
    const assets = Schema.decodeSync(ReleaseAssets)(
      ghRelease("view", tag, "--json", "assets")
    ).assets.map(({ name }) => name);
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
        name: `Buy ${settings.name} ·`,
      });
      await expect(buy).toHaveCount(1);
      expect(await buy.getAttribute("href")).toBe(
        `/api/checkout?item=${product}`
      );
      // Each Buy request opens a checkout, so crawlers must not follow it.
      expect(await buy.getAttribute("rel")).toBe("nofollow");
      if (!state.storeVerified) {
        await verifyStoreCanSell(request, product);
        state.storeVerified = true;
      }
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
