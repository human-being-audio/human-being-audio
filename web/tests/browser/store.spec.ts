import { expect, test, type Page } from "@playwright/test";
import { STUDIO } from "../../lib/catalog.mjs";
import { PORTAL, SUPPORT_EMAIL } from "../../lib/store.mjs";

// Record what the page reports to Vercel Analytics: track() calls window.va, which the analytics
// script would define on Vercel and which is absent here.
async function recordAnalytics(page: Page) {
  await page.addInitScript(() => {
    const events: { name: string }[] = [];
    Object.assign(window, {
      __events: events,
      va: (kind: string, event: { name: string }) => kind === "event" && events.push(event),
    });
  });
}

function completed(page: Page) {
  return page.evaluate(
    () => (window as unknown as { __events: { name: string }[] }).__events
      .filter(({ name }) => name === "checkout_completed").length,
  );
}

test("the thanks page counts a checkout only when Polar returns the buyer with its id", async ({ page }) => {
  await recordAnalytics(page);
  await page.goto("/thanks?checkout_id=c1");
  await expect(page.getByRole("heading", { level: 1 })).toHaveText("Thank you");
  await expect.poll(() => completed(page)).toBe(1);

  await page.goto("/thanks");
  await expect(page.getByRole("heading", { level: 1 })).toHaveText("Thank you");
  // Wait until React has hydrated the page and its effects have had their turn, then expect none.
  await page.waitForFunction(() =>
    Object.keys(document.querySelector("main")!).some((key) => key.startsWith("__react")),
  );
  await page.evaluate(() => new Promise((resolve) => setTimeout(resolve, 250)));
  expect(await completed(page)).toBe(0);
});

test("robots.txt keeps crawlers off the checkout route", async ({ request }) => {
  const response = await request.get("/robots.txt");
  expect(response.ok()).toBe(true);
  const text = await response.text();
  expect(text).toMatch(/^User-Agent: \*$/m);
  expect(text).toMatch(/^Disallow: \/api\/$/m);
});

async function fitsTheScreen(page: Page) {
  const widths = test.info().project.name === "mobile" ? [320, 390] : [page.viewportSize()!.width];
  for (const width of widths) {
    await page.setViewportSize({ width, height: 800 });
    expect(await page.evaluate(() => document.documentElement.scrollWidth), `${page.url()} at ${width}px`).toBe(width);
  }
}

test("every page's header leads to support and about, and its footer to the buyer's downloads", async ({ page }) => {
  for (const path of ["/", "/plugins/tract-form", "/learn", "/thanks", "/support", "/about"]) {
    await page.goto(path);
    const nav = page.getByRole("navigation", { name: "Primary" });
    await expect(nav.getByRole("link", { name: "Support", exact: true })).toHaveAttribute("href", "/support");
    await expect(nav.getByRole("link", { name: "About", exact: true })).toHaveAttribute("href", "/about");
    const footer = page.locator(".site-footer");
    await expect(footer.getByRole("link", { name: "Your downloads ↗" })).toHaveAttribute("href", PORTAL);
    await expect(footer.getByRole("link", { name: SUPPORT_EMAIL })).toHaveAttribute("href", "mailto:" + SUPPORT_EMAIL);
  }
});

test("the support page leads with the way to a buyer's downloads", async ({ page }) => {
  await page.goto("/support");
  await expect(page.getByRole("heading", { level: 1 })).toHaveText("Your downloads, updates and help");
  await expect(page.locator('link[rel="canonical"]')).toHaveAttribute("href", new URL("/support", STUDIO.website).href);
  // A returning buyer's first link on the page is the portal, before any other help.
  await expect(page.locator("main a").first()).toHaveAttribute("href", PORTAL);
  await expect(page.locator("main section").first().getByRole("heading", { level: 2 })).toHaveText("Get your downloads");
  await expect(page.locator(`main a[href="mailto:${SUPPORT_EMAIL}"]`).first()).toBeAttached();
  await fitsTheScreen(page);
});

test("the about page carries the founder's note", async ({ page }) => {
  await page.goto("/about");
  await expect(page.getByRole("heading", { level: 1 })).toHaveText("About Human Being Audio");
  await expect(page.locator('link[rel="canonical"]')).toHaveAttribute("href", new URL("/about", STUDIO.website).href);
  await expect(page.locator("main")).toContainText("I created Human Being Audio while recovering from spine surgery.");
  await fitsTheScreen(page);
});
