import { expect, test } from "@playwright/test";
import type { Page } from "@playwright/test";

import { PRODUCTS } from "../../lib/catalog.ts";
import { BUNDLE, checkoutHref, PAID_SLUGS, storeKey } from "../../lib/store.ts";
import { pluginPath } from "../../lib/structured-data.ts";
import { UTM_STORAGE_KEY } from "../../lib/utm.ts";

const [paid] = PAID_SLUGS;
const free = PRODUCTS.find(({ tier }) => tier === "free");

// Record what the page reports to Vercel Analytics: track() calls window.va, which the analytics
// script would define on Vercel and which is absent here. The tab's session storage keeps the
// record across the Buy press's navigation.
const recordAnalytics = async (page: Page): Promise<void> => {
  await page.addInitScript(() => {
    Reflect.set(window, "va", (kind: string, event: unknown) => {
      if (kind === "event") {
        const events: unknown = JSON.parse(
          sessionStorage.getItem("__events") ?? "[]"
        );
        const recorded: unknown[] = Array.isArray(events) ? events : [];
        sessionStorage.setItem(
          "__events",
          JSON.stringify([...recorded, event])
        );
      }
    });
  });
};

// Where a Buy press goes, stopped before /api/checkout opens a Polar checkout.
const checkoutRequests = async (page: Page): Promise<string[]> => {
  const seen: string[] = [];
  await page.route("**/api/checkout**", async (route) => {
    seen.push(route.request().url());
    await route.fulfill({ body: "checkout", contentType: "text/plain" });
  });
  return seen;
};

// The page's own Buy link for the plugin or the bundle when this build sells them; a build without
// a store (CI's) renders none, so the test adds one as the offer renders it.
const buyLink = async (page: Page, slug: string) => {
  const own = page
    .locator(`a[data-track="buy"][data-product="${slug}"]`)
    .filter({ visible: true });
  if ((await own.count()) === 0) {
    await page.evaluate(
      ({ href, product }) => {
        const link = document.createElement("a");
        link.href = href;
        link.dataset.track = "buy";
        link.dataset.product = product;
        link.rel = "nofollow";
        link.textContent = "Buy";
        document.querySelector("main")?.prepend(link);
      },
      { href: checkoutHref(BUNDLE), product: storeKey(BUNDLE) }
    );
    return page
      .locator(`a[data-track="buy"][data-product="${storeKey(BUNDLE)}"]`)
      .first();
  }
  return own.first();
};

const hydrated = async (page: Page): Promise<void> => {
  await page.waitForFunction(() => {
    const main = document.querySelector("main");
    return (
      main !== null &&
      Object.keys(main).some((key) => key.startsWith("__react"))
    );
  });
};

test("a Buy press takes the utm_* the visitor landed with to the checkout, pages later", async ({
  page,
}) => {
  test.skip(paid === undefined, "no paid plugin");
  await recordAnalytics(page);
  const seen = await checkoutRequests(page);
  await page.goto("/?utm_source=test&utm_medium=x&utm_campaign=y");
  await expect
    .poll(
      async () =>
        await page.evaluate(
          (key) => sessionStorage.getItem(key),
          UTM_STORAGE_KEY
        )
    )
    .not.toBeNull();
  await page.goto("/faq");
  await page.goto(paid === undefined ? "/" : pluginPath(paid));
  await hydrated(page);
  const link = await buyLink(page, paid ?? "");
  const before = await link.getAttribute("href");
  const product = await link.getAttribute("data-product");
  expect(before).not.toContain("utm_");
  await link.click();
  await expect.poll(() => seen.length).toBe(1);
  const url = new URL(seen[0] ?? "");
  expect(url.pathname).toBe("/api/checkout");
  expect(new URL(before ?? "", url).searchParams.get("item")).toBe(
    url.searchParams.get("item")
  );
  expect(Object.fromEntries(url.searchParams)).toMatchObject({
    utm_campaign: "y",
    utm_medium: "x",
    utm_source: "test",
  });
  const events = await page.evaluate((): unknown =>
    JSON.parse(sessionStorage.getItem("__events") ?? "[]")
  );
  expect(events).toContainEqual({
    data: { product, source: "test" },
    name: "buy",
  });
});

test("a visit that came without utm_* sends none to the checkout", async ({
  page,
}) => {
  test.skip(paid === undefined, "no paid plugin");
  const seen = await checkoutRequests(page);
  await page.goto(paid === undefined ? "/" : pluginPath(paid));
  await hydrated(page);
  const link = await buyLink(page, paid ?? "");
  await link.click();
  await expect.poll(() => seen.length).toBe(1);
  const keys = [...new URL(seen[0] ?? "").searchParams.keys()];
  expect(keys.filter((key) => key.startsWith("utm_"))).toEqual([]);
});

test("every Buy and download link on the page carries what the analytics count it by", async ({
  page,
}) => {
  for (const path of [
    "/",
    ...(paid === undefined ? [] : [pluginPath(paid)]),
    ...(free === undefined ? [] : [pluginPath(free.slug)]),
  ]) {
    // oxlint-disable-next-line no-await-in-loop
    await page.goto(path);
    // oxlint-disable-next-line no-await-in-loop
    const buys = await page
      .locator('a[href^="/api/checkout"]')
      .evaluateAll((links: HTMLAnchorElement[]) =>
        links.map((link) => ({
          product: link.dataset.product,
          track: link.dataset.track,
        }))
      );
    for (const buy of buys) {
      expect(buy.track, path).toBe("buy");
      expect(buy.product, path).toBeTruthy();
    }
    // oxlint-disable-next-line no-await-in-loop
    const downloads = await page
      .locator('a[href*="/releases/download/"]')
      .evaluateAll((links: HTMLAnchorElement[]) =>
        links.map((link) => ({
          os: link.dataset.os,
          product: link.dataset.product,
          track: link.dataset.track,
        }))
      );
    for (const download of downloads) {
      expect(download.track, path).toBe("download");
      expect(download.product, path).toBeTruthy();
      expect(download.os, path).toBeTruthy();
    }
  }
});
