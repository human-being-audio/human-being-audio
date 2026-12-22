import { existsSync } from "node:fs";
import { setTimeout as delay } from "node:timers/promises";

import { expect, test } from "@playwright/test";
import type { Page } from "@playwright/test";

import { PRODUCTS, STUDIO, STUDIO_CHANNELS } from "../../lib/catalog.ts";
import {
  POLAR_BUYER_TERMS,
  POLAR_PRIVACY,
  REFUND_DAYS,
  REFUND_PROMISE,
  SUPPORT_REPLY_DAYS,
  TRADEMARKS,
} from "../../lib/legal.ts";
import { PORTAL, SUPPORT_EMAIL } from "../../lib/store.ts";
import { pluginPath } from "../../lib/structured-data.ts";
import {
  allowPerPage,
  paidOnly,
  fitsTheScreen,
  requireBoundingBox,
  requireViewport,
  runSequentially,
  scrollInstant,
  waitForFonts,
} from "./helpers.ts";

const SOURCE_ON_MAIN = `${STUDIO.repository}/tree/main/`;

// Record what the page reports to Vercel Analytics: track() calls window.va, which the analytics
// script would define on Vercel and which is absent here.
const recordAnalytics = async (page: Page): Promise<void> => {
  await page.addInitScript(() => {
    const events: { name: string }[] = [];
    Reflect.set(window, "__events", events);
    Reflect.set(window, "va", (kind: string, event: { name: string }) => {
      if (kind === "event") {
        events.push(event);
      }
    });
  });
};

const completed = async (page: Page): Promise<number> =>
  await page.evaluate(() => {
    const raw: unknown = Reflect.get(window, "__events");
    if (!Array.isArray(raw)) {
      return 0;
    }
    return raw.filter(
      (entry: unknown): entry is { name: string } =>
        typeof entry === "object" &&
        entry !== null &&
        "name" in entry &&
        entry.name === "checkout_completed"
    ).length;
  });

test("the thanks page counts a checkout only when Polar returns the buyer with its id", async ({
  page,
}) => {
  await recordAnalytics(page);
  await page.goto("/thanks?checkout_id=c1");
  await expect(page.getByRole("heading", { level: 1 })).toHaveText("Thank you");
  await expect.poll(async () => await completed(page)).toBe(1);

  await page.goto("/thanks");
  await expect(page.getByRole("heading", { level: 1 })).toHaveText("Thank you");
  // Wait until React has hydrated the page and its effects have had their turn, then expect none.
  await page.waitForFunction(() => {
    const main = document.querySelector("main");
    return (
      main !== null &&
      Object.keys(main).some((key) => key.startsWith("__react"))
    );
  });
  await delay(250);
  expect(await completed(page)).toBe(0);
});

test("robots.txt keeps crawlers off the checkout route", async ({
  request,
}) => {
  const response = await request.get("/robots.txt");
  expect(response.ok()).toBe(true);
  const text = await response.text();
  expect(text).toMatch(/^User-Agent: \*$/mu);
  expect(text).toMatch(/^Disallow: \/api\/$/mu);
});

// The first paid plug-in the site lists, when it lists any (lib/listing.ts).
const PAID_PAGE = PRODUCTS.find((product) => product.tier === "paid");

const PAGES = [
  "/",
  ...(PAID_PAGE === undefined ? [] : [pluginPath(PAID_PAGE.slug)]),
  "/plugins/pole-field",
  "/learn",
  "/learn/pole-field",
  "/thanks",
  "/support",
  "/faq",
  "/about",
  "/press",
  "/how-we-build",
  "/terms",
  "/privacy",
] as const;

test("every page's header leads to support and about, and its footer to the buyer's downloads and the policies", async ({
  page,
}) => {
  await runSequentially(PAGES, async (path) => {
    await page.goto(path);
    const nav = page.getByRole("navigation", { name: "Primary" });
    await expect(
      nav.getByRole("link", { exact: true, name: "Support" })
    ).toHaveAttribute("href", "/support");
    await expect(
      nav.getByRole("link", { exact: true, name: "About" })
    ).toHaveAttribute("href", "/about");
    const footer = page.locator(".site-footer");
    await expect(
      footer.getByRole("link", { name: "Your downloads ↗" })
    ).toHaveAttribute("href", PORTAL);
    await expect(
      footer.getByRole("link", { name: SUPPORT_EMAIL })
    ).toHaveAttribute("href", `mailto:${SUPPORT_EMAIL}`);
    await expect(
      footer.getByRole("link", { exact: true, name: "Terms of sale" }),
      path
    ).toHaveAttribute("href", "/terms");
    await expect(
      footer.getByRole("link", { exact: true, name: "Privacy" }),
      path
    ).toHaveAttribute("href", "/privacy");
    await expect(
      footer.getByRole("link", { exact: true, name: "Press" }),
      path
    ).toHaveAttribute("href", "/press");
    await expect(
      footer.getByRole("link", { name: "Studio source ↗" }),
      path
    ).toHaveAttribute("href", STUDIO.repository);
    await expect(
      footer.getByRole("link", { exact: true, name: "How we build" }),
      path
    ).toHaveAttribute("href", "/how-we-build");
    // Each of the studio's channels, and none while lib/catalog.ts lists none.
    await Promise.all(
      STUDIO_CHANNELS.map(async ({ href, name }) => {
        await expect(
          footer.getByRole("link", { exact: true, name: `${name} ↗` }),
          path
        ).toHaveAttribute("href", href);
      })
    );
    await expect(
      footer.locator('a[href*="discord"], a[href*="youtube.com"]'),
      path
    ).toHaveCount(STUDIO_CHANNELS.length);
  });
});

test("the support page leads with the way to a buyer's downloads", async ({
  page,
}) => {
  await page.goto("/support");
  await expect(page.getByRole("heading", { level: 1 })).toHaveText(
    "Your downloads, updates and help"
  );
  await expect(page.locator('link[rel="canonical"]')).toHaveAttribute(
    "href",
    new URL("/support", STUDIO.website).href
  );
  // A returning buyer's first link on the page is the portal, before any other help.
  await expect(page.locator("main a").first()).toHaveAttribute("href", PORTAL);
  await expect(
    page.locator("main section").first().getByRole("heading", { level: 2 })
  ).toHaveText("Get your downloads");
  await expect(
    page.locator(`main a[href="mailto:${SUPPORT_EMAIL}"]`).first()
  ).toBeAttached();
  await expect(
    page
      .locator("main details", { hasText: "An invoice" })
      .locator(`a[href="${PORTAL}"]`)
  ).toBeAttached();
  await fitsTheScreen(page);
});

test("the terms of sale name Polar as the seller, the refund window, support and the license", async ({
  page,
}) => {
  await page.goto("/terms");
  await expect(page.getByRole("heading", { level: 1 })).toHaveText(
    "Terms of sale"
  );
  await expect(page.locator('link[rel="canonical"]')).toHaveAttribute(
    "href",
    new URL("/terms", STUDIO.website).href
  );
  const main = page.locator("main");
  await expect(
    main.getByRole("link", { name: "Polar’s buyer terms ↗" })
  ).toHaveAttribute("href", POLAR_BUYER_TERMS);
  await expect(main.locator("#refunds")).toContainText(
    `within ${REFUND_DAYS} days of buying`
  );
  await expect(main.locator("#support")).toContainText(
    `within ${SUPPORT_REPLY_DAYS} business days`
  );
  await expect(main.locator("#license")).toContainText(
    "PolyForm Noncommercial License 1.0.0"
  );
  await expect(
    main.locator("#license").getByRole("link", { name: "trademark policy ↗" })
  ).toHaveAttribute("href", TRADEMARKS);
  await expect(
    main.locator(`a[href="mailto:${SUPPORT_EMAIL}"]`).first()
  ).toBeAttached();
  await fitsTheScreen(page);
});

test("the privacy page says what the site counts, what Polar keeps and when Afterbar sends data", async ({
  page,
}) => {
  await page.goto("/privacy");
  await expect(page.getByRole("heading", { level: 1 })).toHaveText("Privacy");
  await expect(page.locator('link[rel="canonical"]')).toHaveAttribute(
    "href",
    new URL("/privacy", STUDIO.website).href
  );
  const main = page.locator("main");
  await expect(main.locator("#site")).toContainText("Vercel Web Analytics");
  await expect(
    main.getByRole("link", { name: "Polar’s privacy policy ↗" })
  ).toHaveAttribute("href", POLAR_PRIVACY);
  await expect(main.locator("#plugins")).toContainText("directly to OpenAI");
  await expect(
    main.locator(`a[href="mailto:${SUPPORT_EMAIL}"]`).first()
  ).toBeAttached();
  await fitsTheScreen(page);
});

test("a paid plug-in's offer leads to the terms and privacy", async ({
  page,
}) => {
  paidOnly();
  await page.goto(PAID_PAGE === undefined ? "/" : pluginPath(PAID_PAGE.slug));
  const offer = page.locator(".offer");
  await expect(offer).toContainText(REFUND_PROMISE);
  await expect(
    offer.getByRole("link", { name: "Terms of sale" })
  ).toHaveAttribute("href", "/terms");
  await expect(offer.getByRole("link", { name: "Privacy" })).toHaveAttribute(
    "href",
    "/privacy"
  );
});

test("thanks and support lead to the terms and privacy; a free plug-in's offer doesn't", async ({
  page,
}) => {
  await page.goto("/plugins/pole-field");
  await expect(page.locator(".offer")).toBeVisible();
  await expect(page.locator(".offer a[href='/terms']")).toHaveCount(0);

  await runSequentially(["/thanks", "/support"], async (path) => {
    await page.goto(path);
    await expect(
      page.locator("main a[href='/terms']").first(),
      path
    ).toBeAttached();
    await expect(
      page.locator("main a[href='/privacy']").first(),
      path
    ).toBeAttached();
  });
});

test("a paid plug-in's offer and buy bar lead to the buyers' questions", async ({
  page,
}) => {
  paidOnly();
  await page.goto(PAID_PAGE === undefined ? "/" : pluginPath(PAID_PAGE.slug));
  await expect(
    page
      .locator(".offer")
      .getByRole("link", { name: "Questions before buying" })
  ).toHaveAttribute("href", "/faq");
  // The buy bar stays hidden until the offer scrolls away, so find its link by selector.
  await expect(page.locator(".buybar a[href='/faq']")).toHaveText(
    "Questions before buying"
  );
});

test("the buyers' questions answer them, and a free plug-in's offer and buy bar don't lead there", async ({
  page,
}) => {
  await page.goto("/plugins/pole-field");
  await expect(page.locator(".offer a[href='/faq']")).toHaveCount(0);
  await expect(page.locator(".buybar a[href='/faq']")).toHaveCount(0);

  await page.goto("/faq");
  const main = page.locator("main");
  await expect(main.getByRole("heading", { level: 1 })).toHaveText(
    "Questions before buying"
  );
  await expect(main).toContainText(REFUND_PROMISE);
  await expect(main).toContainText(
    `within ${SUPPORT_REPLY_DAYS} business days`
  );
  await expect(
    main.getByRole("link", { name: "How refunds work" })
  ).toHaveAttribute("href", "/terms#refunds");
  await expect(
    main.getByRole("link", { name: "Polar’s buyer terms ↗" })
  ).toHaveAttribute("href", POLAR_BUYER_TERMS);
  await fitsTheScreen(page);
});

test("the addresses people guess for the policies lead to them", async ({
  page,
}) => {
  const redirects: readonly (readonly [string, string])[] = [
    ["/legal", "/terms"],
    ["/refunds", "/terms#refunds"],
    ["/license", "/terms#license"],
    ["/licence", "/terms#license"],
    ["/eula", "/terms#license"],
  ];
  await runSequentially(redirects, async ([path, landing]) => {
    const response = await page.goto(path);
    expect(response?.ok(), path).toBe(true);
    const current = new URL(page.url());
    expect(`${current.pathname}${current.hash}`, path).toBe(landing);
  });
});

test("the about page carries the founder's note", async ({ page }) => {
  await page.goto("/about");
  await expect(page.getByRole("heading", { level: 1 })).toHaveText(
    "About Human Being Audio"
  );
  await expect(page.locator('link[rel="canonical"]')).toHaveAttribute(
    "href",
    new URL("/about", STUDIO.website).href
  );
  await expect(page.locator("main")).toContainText(
    "I created Human Being Audio while recovering from spine surgery."
  );
  await expect(page.locator("main")).not.toContainText("for the year");
  await expect(
    page.locator("main section").last().getByText("Sean", { exact: true })
  ).toBeVisible();
  await fitsTheScreen(page);
});

test("the press kit offers the mark, a paragraph, the contact and every plug-in's pictures at full size", async ({
  page,
  request,
}) => {
  allowPerPage(PRODUCTS.length);
  await page.goto("/press");
  await expect(page.getByRole("heading", { level: 1 })).toHaveText("Press kit");
  await expect(page.locator('link[rel="canonical"]')).toHaveAttribute(
    "href",
    new URL("/press", STUDIO.website).href
  );
  const main = page.locator("main");
  await expect(main).toContainText(
    `${STUDIO.publisher}’s plugins are written with AI coding agents`
  );
  await expect(
    main.getByRole("link", { name: SUPPORT_EMAIL }).first()
  ).toHaveAttribute("href", `mailto:${SUPPORT_EMAIL}`);
  const markLinks = await main
    .locator("#mark-title + .press-mark a")
    .evaluateAll((links) =>
      links.map((link) => link.getAttribute("href") ?? "")
    );
  expect(markLinks).toHaveLength(2);
  await runSequentially(markLinks, async (href) => {
    const response = await request.get(href);
    expect(response.ok(), href).toBe(true);
  });

  // Every plug-in has pictures today: tests/media.test.ts requires a demo or a screenshot.
  const products = main.locator("[data-press]");
  await expect(products).toHaveCount(PRODUCTS.length);
  const byProduct: string[][] = [];
  await runSequentially(PRODUCTS, async ({ name, slug }) => {
    const item = main.locator(`[data-press="${slug}"]`);
    await expect(item.getByRole("link", { exact: true, name })).toHaveAttribute(
      "href",
      pluginPath(slug)
    );
    const lead = item.locator(".press-shots__lead img");
    await lead.scrollIntoViewIfNeeded();
    await expect
      .poll(
        async () =>
          await lead.evaluate((image: HTMLImageElement) => image.naturalWidth)
      )
      .toBeGreaterThan(0);
    const files = await item
      .locator(".press-shots__files a")
      .evaluateAll((links) =>
        links.map((link) => link.getAttribute("href") ?? "")
      );
    expect(files.length, slug).toBeGreaterThan(0);
    byProduct.push(files);
  });
  // Scrolling the one page must stay sequential. Check three products at a time
  // so their files don't use up the whole test's time in series.
  const concurrency = 3;
  await Promise.all(
    Array.from({ length: concurrency }, async (_, lane) => {
      const links = byProduct
        .filter((_urls, i) => i % concurrency === lane)
        .flat();
      await runSequentially(links, async (href) => {
        // main holds this checkout's files once the pull request lands, a renamed folder's included.
        if (href.startsWith(SOURCE_ON_MAIN)) {
          const folder = href.slice(SOURCE_ON_MAIN.length);
          expect(
            existsSync(new URL(`../../../${folder}`, import.meta.url)),
            `${href} names no folder of this repository`
          ).toBe(true);
          return;
        }
        const response = await request.head(href);
        expect(response.ok(), href).toBe(true);
      });
    })
  );
  await fitsTheScreen(page);
});

test("every page carries the AI-assistance note, pinned on desktop and resting below the footer on phones", async ({
  page,
}) => {
  const isMobile = test.info().project.name === "mobile";
  await runSequentially(PAGES, async (path) => {
    await page.goto(path);
    const note = page.getByRole("complementary", {
      name: "How our plugins are made",
    });
    await expect(note, path).toContainText(
      "Like much modern software, our plugins are written with AI assistance"
    );
    await expect(
      note.getByRole("link", { name: "How we build" })
    ).toHaveAttribute("href", "/how-we-build");
    if (isMobile) {
      expect(
        await note.evaluate((element) => getComputedStyle(element).position),
        path
      ).toBe("static");
    } else {
      const bottom = async (): Promise<number> => {
        const box = await requireBoundingBox(note, `${path} ai note`);
        return Math.round(box.y + box.height);
      };
      const { height } = requireViewport(page);
      await expect.poll(bottom, { message: `${path} at the top` }).toBe(height);
      await scrollInstant(page, "middle");
      await expect
        .poll(bottom, { message: `${path} half way down` })
        .toBe(height);
    }
    // At the end of the page the note rests below the footer rather than covering it. The site scrolls
    // smoothly, so these scrolls are instant: the boxes are measured where the scroll ends.
    await scrollInstant(page, "bottom");
    const footer = await requireBoundingBox(
      page.locator(".site-footer"),
      `${path} footer`
    );
    const box = await requireBoundingBox(note, `${path} ai note`);
    expect(Math.round(footer.y + footer.height), path).toBeLessThanOrEqual(
      Math.round(box.y) + 1
    );
    await fitsTheScreen(page);
  });
});

test("a plug-in page's buy bar sits clear of the AI note and keeps phone sticky chrome within 20% of the screen", async ({
  page,
}) => {
  const isMobile = test.info().project.name === "mobile";
  await page.goto("/plugins/pole-field");
  const bar = page.getByRole("complementary", { name: "Get Pole Field" });
  const note = page.getByRole("complementary", {
    name: "How our plugins are made",
  });

  if (!isMobile) {
    await scrollInstant(page, "middle");
    await expect
      .poll(async () => {
        const [barBox, noteBox] = await Promise.all([
          requireBoundingBox(bar, "buy bar"),
          requireBoundingBox(note, "ai note"),
        ]);
        return Math.round(barBox.y + barBox.height) - Math.round(noteBox.y);
      })
      .toBe(0);
    return;
  }

  const phoneViewports = [
    { height: 667, width: 375 },
    { height: 844, width: 390 },
  ] as const;

  await runSequentially(phoneViewports, async (viewport) => {
    await page.setViewportSize(viewport);
    await waitForFonts(page);
    await scrollInstant(page, "middle");

    const label = `${viewport.width}x${viewport.height}`;
    // Wait for the scroll-driven buybar reveal animation to settle at the bottom edge.
    await expect
      .poll(
        async () => {
          const box = await requireBoundingBox(bar, `${label} buybar`);
          return Math.round(box.y + box.height);
        },
        { message: `${label} buybar flush at bottom` }
      )
      .toBe(viewport.height);

    const metrics = await page.evaluate(() => {
      const measured = [".site-header", ".buybar", ".ai-note"].map(
        (selector) => {
          const element = document.querySelector(selector);
          if (element === null) {
            throw new Error(`Missing element ${selector}`);
          }
          const rect = element.getBoundingClientRect();
          const style = getComputedStyle(element);
          return {
            bottom: rect.bottom,
            height: rect.height,
            position: style.position,
            top: rect.top,
          };
        }
      );
      const [header, buybar, ainote] = measured;
      if (
        header === undefined ||
        buybar === undefined ||
        ainote === undefined
      ) {
        throw new Error("Expected header, buybar, and ai-note measurements");
      }
      const stickyHeight = measured
        .filter(
          (element) =>
            element.position === "sticky" || element.position === "fixed"
        )
        .reduce((sum, element) => sum + element.height, 0);
      const navLinks = [
        ...document.querySelectorAll(".site-header .nav a"),
      ].map((element) => ({
        fontSize: Number(
          getComputedStyle(element).fontSize.replace(/px$/u, "")
        ),
        left: element.getBoundingClientRect().left,
        right: element.getBoundingClientRect().right,
      }));
      return {
        ainote,
        buybar,
        header,
        navLinks,
        scrollWidth: document.documentElement.scrollWidth,
        stickyHeight,
      };
    });

    expect(metrics.scrollWidth, label).toBe(viewport.width);
    expect(
      metrics.header.height,
      `${label} one-row header`
    ).toBeLessThanOrEqual(64);
    expect(
      metrics.stickyHeight / viewport.height,
      `${label} sticky share`
    ).toBeLessThanOrEqual(0.2);
    for (let index = 0; index < metrics.navLinks.length; index += 1) {
      const current = metrics.navLinks[index];
      if (current === undefined) {
        continue;
      }
      expect(
        current.fontSize,
        `${label} nav link ${index} readable`
      ).toBeGreaterThanOrEqual(12);
      if (index > 0) {
        const previous = metrics.navLinks[index - 1];
        if (previous !== undefined) {
          expect(
            current.left,
            `${label} nav link ${index} clear of previous`
          ).toBeGreaterThanOrEqual(previous.right - 0.5);
        }
      }
    }
  });

  // At the bottom of the page, the buy bar stops with the article and never covers the footer or AI note.
  await page.setViewportSize({ height: 667, width: 375 });
  await scrollInstant(page, "bottom");
  const [barBox, footerBox, noteBox] = await Promise.all([
    requireBoundingBox(bar, "buy bar"),
    requireBoundingBox(page.locator(".site-footer"), "footer"),
    requireBoundingBox(note, "ai note"),
  ]);
  expect(Math.round(barBox.y + barBox.height)).toBeLessThanOrEqual(
    Math.round(footerBox.y) + 1
  );
  expect(Math.round(footerBox.y + footerBox.height)).toBeLessThanOrEqual(
    Math.round(noteBox.y) + 1
  );
});

test("the press kit's screenshots download as PNGs and How we build lists every plugin's tests", async ({
  page,
}) => {
  await page.goto("/press");
  const png = page
    .getByRole("definition")
    .filter({ has: page.locator('a[href^="/press/"][href$=".png"]') })
    .first()
    .getByRole("link")
    .first();
  const href = await png.getAttribute("href");
  expect(href).not.toBeNull();
  const response = await page.request.get(href ?? "");
  expect(response.status()).toBe(200);
  expect(response.headers()["content-type"]).toBe("image/png");
  await page.goto("/how-we-build");
  await expect(page.locator("tr[data-evidence]")).toHaveCount(PRODUCTS.length);
});
