import { expect, test, type Page } from "@playwright/test";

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
