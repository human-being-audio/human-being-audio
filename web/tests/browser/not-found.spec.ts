import { expect, test } from "@playwright/test";

import { PORTAL } from "../../lib/store.ts";
import { noSideScroll } from "./helpers.ts";

for (const missingPath of ["/nope", "/plugins/nope"]) {
  test(`${missingPath} renders the studio 404 page with status 404, title, landmark and working links`, async ({
    page,
  }) => {
    const errors: string[] = [];
    page.on("pageerror", (error) => {
      errors.push(error.message);
    });

    const response = await page.goto(missingPath);
    expect(response?.status(), missingPath).toBe(404);
    await expect(page).toHaveTitle("Page not found · Human Being Audio");
    await expect(page.locator('meta[name="robots"]')).toHaveAttribute(
      "content",
      /noindex/iu
    );
    await expect(page.locator('link[rel="canonical"]')).toHaveCount(0);
    await expect(page.locator('meta[property="og:url"]')).toHaveCount(0);

    const main = page.locator("main#main");
    await expect(main).toHaveCount(1);
    await expect(page.locator('a.skip[href="#main"]')).toHaveCount(1);
    await expect(main.getByRole("heading", { level: 1 })).toHaveText(
      "Page not found"
    );

    await expect(main.locator('a[href="/plugins"]').first()).toBeVisible();
    await expect(main.locator('a[href="/support"]').first()).toBeVisible();
    await expect(main.locator(`a[href="${PORTAL}"]`).first()).toBeVisible();

    await noSideScroll(page);
    expect(errors).toEqual([]);
  });
}

test("links on the 404 page navigate to Support and the plug-ins catalogue, and the landmark works without JS", async ({
  page,
  browser,
  baseURL,
}) => {
  await page.goto("/nope");
  await page.locator('main#main a[href="/support"]').first().click();
  await expect(page).toHaveURL(/\/support$/u);
  await expect(page.getByRole("heading", { level: 1 })).toHaveText(
    "Your downloads, updates and help"
  );

  await page.goto("/nope");
  await page.locator('main#main a[href="/plugins"]').first().click();
  await expect(page).toHaveURL(/\/plugins$/u);

  const context = await browser.newContext({ javaScriptEnabled: false });
  const noJsPage = await context.newPage();
  const res = await noJsPage.goto(`${baseURL ?? ""}/nope`);
  expect(res?.status()).toBe(404);
  await expect(noJsPage.locator("main#main")).toHaveCount(1);
  await expect(noJsPage.locator("main#main h1")).toHaveText("Page not found");
  await context.close();
});
