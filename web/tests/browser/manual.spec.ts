import { expect, test } from "@playwright/test";

import { PRODUCT_SLUGS } from "../../lib/catalog.ts";
import { manualHtml } from "../../lib/manual-html.ts";
import { runSequentially } from "./helpers.ts";

const words = (text: string | null): string =>
  (text ?? "").replaceAll(/\s+/gu, "");

// Every installer carries the manual as one HTML file (factory/release/release.py manual); it must read
// exactly as the website's page, word for word.
test("each installer's manual reads as the website's", async ({
  page,
}, testInfo) => {
  test.skip(
    testInfo.project.name !== "desktop",
    "the words are the same at any size"
  );
  await runSequentially(PRODUCT_SLUGS, async (slug) => {
    await page.goto(`/plugins/${slug}/manual`);
    const site = words(await page.locator("main").textContent());
    await page.setContent(manualHtml(slug));
    const packaged = words(await page.locator("main").textContent());
    expect(packaged, slug).toBe(site);
  });
});
