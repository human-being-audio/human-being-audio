import { expect, test, type Page } from "@playwright/test";
import { PORTAL } from "../../lib/store.mjs";

async function noSideScroll(page: Page) {
  const viewport = page.viewportSize()!;
  const widths = test.info().project.name === "mobile" ? [320, 390, viewport.width] : [viewport.width];
  for (const width of widths) {
    await page.setViewportSize({ width, height: viewport.height });
    await page.evaluate(() => document.fonts.ready);
    expect(await page.evaluate(() => document.documentElement.scrollWidth), `${page.url()} at ${width}px`).toBe(width);
  }
  await page.setViewportSize(viewport);
}

for (const missingPath of ["/nope", "/plugins/nope"]) {
  test(`${missingPath} renders the studio 404 page with status 404, title, landmark and working links`, async ({
    page,
  }) => {
    const errors: string[] = [];
    page.on("pageerror", (e) => errors.push(e.message));

    const response = await page.goto(missingPath);
    expect(response?.status(), missingPath).toBe(404);
    await expect(page).toHaveTitle("Page not found · Human Being Audio");
    await expect(page.locator('meta[name="robots"]')).toHaveAttribute("content", /noindex/i);
    await expect(page.locator('link[rel="canonical"]')).toHaveCount(0);

    const main = page.locator("main#main");
    await expect(main).toHaveCount(1);
    await expect(page.locator('a.skip[href="#main"]')).toHaveCount(1);
    await expect(main.getByRole("heading", { level: 1 })).toHaveText("Page not found");

    await expect(main.locator('a[href="/#plugins"]').first()).toBeVisible();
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
  await expect(page).toHaveURL(/\/support$/);
  await expect(page.getByRole("heading", { level: 1 })).toHaveText("Your downloads, updates and help");

  await page.goto("/nope");
  await page.locator('main#main a[href="/#plugins"]').first().click();
  await expect(page).toHaveURL(/\/#plugins$/);

  const context = await browser.newContext({ javaScriptEnabled: false });
  const noJsPage = await context.newPage();
  const res = await noJsPage.goto(`${baseURL}/nope`);
  expect(res?.status()).toBe(404);
  await expect(noJsPage.locator("main#main")).toHaveCount(1);
  await expect(noJsPage.locator("main#main h1")).toHaveText("Page not found");
  await context.close();
});
