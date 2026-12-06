import { expect, test, type Page } from "@playwright/test";
import { STUDIO } from "../../lib/catalog.mjs";
import { POLAR_BUYER_TERMS, POLAR_PRIVACY, REFUND_DAYS, REFUND_PROMISE, SUPPORT_REPLY_DAYS, TRADEMARKS } from "../../lib/legal.mjs";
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

const PAGES = [
  "/",
  "/plugins/tract-form",
  "/plugins/pole-field",
  "/learn",
  "/learn/pole-field",
  "/thanks",
  "/support",
  "/about",
  "/terms",
  "/privacy",
];

test("every page's header leads to support and about, and its footer to the buyer's downloads and the policies", async ({ page }) => {
  for (const path of PAGES) {
    await page.goto(path);
    const nav = page.getByRole("navigation", { name: "Primary" });
    await expect(nav.getByRole("link", { name: "Support", exact: true })).toHaveAttribute("href", "/support");
    await expect(nav.getByRole("link", { name: "About", exact: true })).toHaveAttribute("href", "/about");
    const footer = page.locator(".site-footer");
    await expect(footer.getByRole("link", { name: "Your downloads ↗" })).toHaveAttribute("href", PORTAL);
    await expect(footer.getByRole("link", { name: SUPPORT_EMAIL })).toHaveAttribute("href", "mailto:" + SUPPORT_EMAIL);
    await expect(footer.getByRole("link", { name: "Terms of sale", exact: true }), path).toHaveAttribute("href", "/terms");
    await expect(footer.getByRole("link", { name: "Privacy", exact: true }), path).toHaveAttribute("href", "/privacy");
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

test("the terms of sale name Polar as the seller, the refund window, support and the license", async ({ page }) => {
  await page.goto("/terms");
  await expect(page.getByRole("heading", { level: 1 })).toHaveText("Terms of sale");
  await expect(page.locator('link[rel="canonical"]')).toHaveAttribute("href", new URL("/terms", STUDIO.website).href);
  const main = page.locator("main");
  await expect(main.getByRole("link", { name: "Polar’s buyer terms ↗" })).toHaveAttribute("href", POLAR_BUYER_TERMS);
  await expect(main.locator("#refunds")).toContainText(`within ${REFUND_DAYS} days of buying`);
  await expect(main.locator("#support")).toContainText(`within ${SUPPORT_REPLY_DAYS} business days`);
  await expect(main.locator("#license")).toContainText("GNU Affero General Public License");
  await expect(main.locator("#license").getByRole("link", { name: "trademark policy ↗" })).toHaveAttribute("href", TRADEMARKS);
  await expect(main.locator(`a[href="mailto:${SUPPORT_EMAIL}"]`).first()).toBeAttached();
  await fitsTheScreen(page);
});

test("the privacy page says what the site counts, what Polar keeps and that the plugins send nothing", async ({ page }) => {
  await page.goto("/privacy");
  await expect(page.getByRole("heading", { level: 1 })).toHaveText("Privacy");
  await expect(page.locator('link[rel="canonical"]')).toHaveAttribute("href", new URL("/privacy", STUDIO.website).href);
  const main = page.locator("main");
  await expect(main.locator("#site")).toContainText("Vercel Web Analytics");
  await expect(main.getByRole("link", { name: "Polar’s privacy policy ↗" })).toHaveAttribute("href", POLAR_PRIVACY);
  await expect(main.locator("#plugins")).toContainText("Nothing in them connects to the internet");
  await expect(main.locator(`a[href="mailto:${SUPPORT_EMAIL}"]`).first()).toBeAttached();
  await fitsTheScreen(page);
});

test("a paid plug-in's offer, thanks and support lead to the terms and privacy; a free plug-in's offer doesn't", async ({ page }) => {
  await page.goto("/plugins/tract-form");
  const offer = page.locator(".offer");
  await expect(offer).toContainText(REFUND_PROMISE);
  await expect(offer.getByRole("link", { name: "Terms of sale" })).toHaveAttribute("href", "/terms");
  await expect(offer.getByRole("link", { name: "Privacy" })).toHaveAttribute("href", "/privacy");

  await page.goto("/plugins/pole-field");
  await expect(page.locator(".offer")).toBeVisible();
  await expect(page.locator(".offer a[href='/terms']")).toHaveCount(0);

  for (const path of ["/thanks", "/support"]) {
    await page.goto(path);
    await expect(page.locator("main a[href='/terms']").first(), path).toBeAttached();
    await expect(page.locator("main a[href='/privacy']").first(), path).toBeAttached();
  }
});

test("the addresses people guess for the policies lead to them", async ({ page }) => {
  for (const [path, landing] of [
    ["/legal", "/terms"],
    ["/refunds", "/terms#refunds"],
    ["/license", "/terms#license"],
    ["/licence", "/terms#license"],
    ["/eula", "/terms#license"],
  ]) {
    const response = await page.goto(path);
    expect(response?.ok(), path).toBe(true);
    expect(new URL(page.url()).pathname + new URL(page.url()).hash, path).toBe(landing);
  }
});

test("the about page carries the founder's note", async ({ page }) => {
  await page.goto("/about");
  await expect(page.getByRole("heading", { level: 1 })).toHaveText("About Human Being Audio");
  await expect(page.locator('link[rel="canonical"]')).toHaveAttribute("href", new URL("/about", STUDIO.website).href);
  await expect(page.locator("main")).toContainText("I created Human Being Audio while recovering from spine surgery.");
  await fitsTheScreen(page);
});

test("every page carries the AI-assistance note, pinned on desktop and resting below the footer on phones", async ({
  page,
}) => {
  const isMobile = test.info().project.name === "mobile";
  for (const path of PAGES) {
    await page.goto(path);
    const note = page.getByRole("complementary", { name: "How our plugins are made" });
    await expect(note, path).toContainText("Like much modern software, our plugins are written with AI assistance");
    await expect(note.getByRole("link", { name: "How we work" })).toHaveAttribute("href", "/about#open");
    if (isMobile) {
      expect(await note.evaluate((el) => getComputedStyle(el).position), path).toBe("static");
    } else {
      const bottom = async () => {
        const box = (await note.boundingBox())!;
        return Math.round(box.y + box.height);
      };
      const { height } = page.viewportSize()!;
      await expect.poll(bottom, { message: `${path} at the top` }).toBe(height);
      await page.evaluate(() => window.scrollTo({ top: document.documentElement.scrollHeight / 2, behavior: "instant" }));
      await expect.poll(bottom, { message: `${path} half way down` }).toBe(height);
    }
    // At the end of the page the note rests below the footer rather than covering it. The site scrolls
    // smoothly, so these scrolls are instant: the boxes are measured where the scroll ends.
    await page.evaluate(() => window.scrollTo({ top: document.documentElement.scrollHeight, behavior: "instant" }));
    const footer = (await page.locator(".site-footer").boundingBox())!;
    const box = (await note.boundingBox())!;
    expect(Math.round(footer.y + footer.height), path).toBeLessThanOrEqual(Math.round(box.y) + 1);
    await fitsTheScreen(page);
  }
});

test("a plug-in page's buy bar sits clear of the AI note and keeps phone sticky chrome within 20% of the screen", async ({
  page,
}) => {
  const isMobile = test.info().project.name === "mobile";
  await page.goto("/plugins/tract-form");
  const bar = page.getByRole("complementary", { name: "Get Tract Form" });
  const note = page.getByRole("complementary", { name: "How our plugins are made" });

  if (!isMobile) {
    await page.evaluate(() => window.scrollTo({ top: document.documentElement.scrollHeight / 2, behavior: "instant" }));
    await expect.poll(async () => {
      const [b, n] = [(await bar.boundingBox())!, (await note.boundingBox())!];
      return Math.round(b.y + b.height) - Math.round(n.y);
    }).toBe(0);
    return;
  }

  for (const viewport of [
    { width: 375, height: 667 },
    { width: 390, height: 844 },
  ]) {
    await page.setViewportSize(viewport);
    await page.evaluate(() => document.fonts.ready);
    await page.evaluate(() => window.scrollTo({ top: document.documentElement.scrollHeight / 2, behavior: "instant" }));

    const label = `${viewport.width}x${viewport.height}`;
    // Wait for the scroll-driven buybar reveal animation to settle at the bottom edge.
    await expect.poll(async () => Math.round((await bar.boundingBox())!.y + (await bar.boundingBox())!.height), {
      message: `${label} buybar flush at bottom`,
    }).toBe(viewport.height);

    const metrics = await page.evaluate(() => {
      const measure = (sel: string) => {
        const el = document.querySelector(sel);
        if (!el) return null;
        const rect = el.getBoundingClientRect();
        const style = getComputedStyle(el);
        return {
          position: style.position,
          top: rect.top,
          bottom: rect.bottom,
          height: rect.height,
        };
      };
      const header = measure(".site-header")!;
      const buybar = measure(".buybar")!;
      const ainote = measure(".ai-note")!;
      const stickyHeight = [header, buybar, ainote]
        .filter((el) => el.position === "sticky" || el.position === "fixed")
        .reduce((sum, el) => sum + el.height, 0);
      const navLinks = [...document.querySelectorAll(".site-header .nav a")].map((el) => ({
        fontSize: parseFloat(getComputedStyle(el).fontSize),
        left: el.getBoundingClientRect().left,
        right: el.getBoundingClientRect().right,
      }));
      return {
        header,
        buybar,
        ainote,
        stickyHeight,
        navLinks,
        scrollWidth: document.documentElement.scrollWidth,
      };
    });

    expect(metrics.scrollWidth, label).toBe(viewport.width);
    expect(metrics.header.height, `${label} one-row header`).toBeLessThanOrEqual(64);
    expect(metrics.stickyHeight / viewport.height, `${label} sticky share`).toBeLessThanOrEqual(0.2);
    for (let i = 0; i < metrics.navLinks.length; i++) {
      expect(metrics.navLinks[i].fontSize, `${label} nav link ${i} readable`).toBeGreaterThanOrEqual(12);
      if (i > 0) {
        expect(metrics.navLinks[i].left, `${label} nav link ${i} clear of previous`).toBeGreaterThanOrEqual(
          metrics.navLinks[i - 1].right - 0.5,
        );
      }
    }
  }

  // At the bottom of the page, the buy bar stops with the article and never covers the footer or AI note.
  await page.setViewportSize({ width: 375, height: 667 });
  await page.evaluate(() => window.scrollTo({ top: document.documentElement.scrollHeight, behavior: "instant" }));
  const [barBox, footerBox, noteBox] = await Promise.all([
    bar.boundingBox(),
    page.locator(".site-footer").boundingBox(),
    note.boundingBox(),
  ]);
  expect(Math.round(barBox!.y + barBox!.height)).toBeLessThanOrEqual(Math.round(footerBox!.y) + 1);
  expect(Math.round(footerBox!.y + footerBox!.height)).toBeLessThanOrEqual(Math.round(noteBox!.y) + 1);
});
