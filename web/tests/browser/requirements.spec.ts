import { expect, test } from "@playwright/test";

import { PLATFORM_NAMES, REQUIREMENTS } from "../../lib/requirements.ts";
import { pluginPath } from "../../lib/structured-data.ts";
import { fitsTheScreen, runSequentially } from "./helpers.ts";

test("product heroes stay compact so media shows above the desktop fold while requirements sit under Install and verify", async ({
  page,
}, testInfo) => {
  const isDesktop = testInfo.project.name === "desktop";
  if (isDesktop) {
    await page.setViewportSize({ height: 900, width: 1280 });
  }
  await runSequentially(
    ["pole-field", "kick-stencil"] as const,
    async (slug) => {
      await page.goto(pluginPath(slug));
      await expect(page.locator(".product-hero #requirements")).toHaveCount(0);
      await expect(page.locator("#get #requirements")).toHaveCount(1);
      await expect(
        page.locator('.product-hero .facts a[href="#requirements"]').first()
      ).toBeVisible();

      if (isDesktop) {
        const mediaTop = await page
          .locator(".product-media")
          .evaluate((element) => element.getBoundingClientRect().top);
        expect(mediaTop, `${slug} media top`).toBeLessThan(900);
      }
      await fitsTheScreen(page);
    }
  );
});

test("system requirements switch platforms with zero desktop layout shift and expand host verification", async ({
  page,
}, testInfo) => {
  const isDesktop = testInfo.project.name === "desktop";
  if (isDesktop) {
    await page.setViewportSize({ height: 900, width: 1280 });
  }
  await page.goto(pluginPath("kick-stencil"));

  const card = page.locator("#requirements");
  await card.scrollIntoViewIfNeeded();
  const group = card.getByRole("group", { name: "Operating system" });

  const heights: number[] = [];
  const nextTops: number[] = [];

  await runSequentially(REQUIREMENTS, async ({ platform, system }) => {
    await group.getByText(PLATFORM_NAMES[platform], { exact: true }).click();
    await expect(
      card.locator(`.requirements__panel[data-platform="${platform}"]`)
    ).toBeVisible();
    await expect(
      card.locator(
        `.requirements__panel[data-platform="${platform}"] .requirements__system`
      )
    ).toHaveText(system);
    await Promise.all(
      REQUIREMENTS.filter((other) => other.platform !== platform).map(
        async (other) => {
          await expect(
            card.locator(
              `.requirements__panel[data-platform="${other.platform}"]`
            )
          ).toBeHidden();
        }
      )
    );

    const box = await card.evaluate((element) => ({
      height: element.getBoundingClientRect().height,
      nextTop: element.nextElementSibling?.getBoundingClientRect().top ?? 0,
    }));
    heights.push(box.height);
    nextTops.push(box.nextTop);
  });

  if (isDesktop) {
    expect(Math.max(...heights) - Math.min(...heights)).toBeLessThanOrEqual(
      0.5
    );
    expect(Math.max(...nextTops) - Math.min(...nextTops)).toBeLessThanOrEqual(
      0.5
    );
  }

  // Native radio arrow keys switch tabs without JavaScript.
  const linuxRadio = group.getByRole("radio", { name: PLATFORM_NAMES.linux });
  await linuxRadio.focus();
  await page.keyboard.press("ArrowLeft");
  await expect(
    group.getByRole("radio", { name: PLATFORM_NAMES.windows })
  ).toBeChecked();
  await expect(
    card.locator('.requirements__panel[data-platform="windows"]')
  ).toBeVisible();

  const verification = card.locator(".requirements__details");
  await expect(verification.locator("p")).toBeHidden();
  await verification.locator("summary").click();
  await expect(verification.locator("p")).toBeVisible();
  await expect(verification.locator("p")).toContainText("pluginval");
  await fitsTheScreen(page);
});

test("system requirements work without JavaScript and fit a narrow mobile screen", async ({
  browser,
}) => {
  const context = await browser.newContext({
    javaScriptEnabled: false,
    viewport: { height: 844, width: 390 },
  });
  try {
    const page = await context.newPage();
    await page.goto(pluginPath("kick-stencil"));

    const card = page.locator("#requirements");
    await expect(
      card.locator('.requirements__panel[data-platform="macos"]')
    ).toBeVisible();
    await expect(
      card.locator('.requirements__panel[data-platform="linux"]')
    ).toBeHidden();

    await card
      .getByRole("group", { name: "Operating system" })
      .getByText(PLATFORM_NAMES.linux, { exact: true })
      .click();
    await expect(
      card.locator('.requirements__panel[data-platform="linux"]')
    ).toBeVisible();
    await expect(
      card.locator('.requirements__panel[data-platform="macos"]')
    ).toBeHidden();

    await card.locator(".requirements__details summary").click();
    await expect(card.locator(".requirements__details p")).toBeVisible();
    await fitsTheScreen(page);
  } finally {
    await context.close();
  }
});
