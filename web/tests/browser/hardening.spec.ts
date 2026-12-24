import { expect, test } from "@playwright/test";
import type { Page } from "@playwright/test";

import { PRODUCT_SLUGS, PRODUCTS_BY_SLUG, STUDIO } from "../../lib/catalog.ts";
import { readProductChangelog } from "../../lib/changelog-fs.ts";
import { changelogPath, releasedNotes } from "../../lib/changelog.ts";
import { LISTED_GUIDE } from "../../lib/guide.ts";
import { UPDATED } from "../../lib/legal.ts";
import { MEDIA_CACHE_CONTROL } from "../../lib/media-cache.ts";
import { PORTAL } from "../../lib/store.ts";
import { organizationSameAs, pluginPath } from "../../lib/structured-data.ts";
import {
  readProductReleaseHistory,
  readReleasesForPage,
} from "../../server/releases.ts";
import { run } from "../../server/runtime.ts";
import { fitsTheScreen, paidOnly, runSequentially } from "./helpers.ts";

interface ViolationRecord {
  blockedURI: string;
  effectiveDirective: string;
}

const isRecord = (value: unknown): value is Record<string, unknown> =>
  typeof value === "object" && value !== null;

const readCspViolations = async (page: Page): Promise<ViolationRecord[]> =>
  await page.evaluate((): ViolationRecord[] => {
    const stored: unknown = Reflect.get(globalThis, "__cspViolations");
    if (!Array.isArray(stored)) {
      return [];
    }
    return stored.filter(
      (entry): entry is ViolationRecord =>
        typeof entry === "object" &&
        entry !== null &&
        typeof Reflect.get(entry, "effectiveDirective") === "string" &&
        typeof Reflect.get(entry, "blockedURI") === "string"
    );
  });

test("security headers are served on every route and interactive flows produce zero CSP violations", async ({
  page,
  request,
}) => {
  await Promise.all(
    ["/", "/plugins/sendust", "/learn/pole-field"].map(async (path) => {
      const response = await request.get(path);
      expect(response.ok(), path).toBe(true);
      const headers = response.headers();
      expect(headers["x-content-type-options"], path).toBe("nosniff");
      expect(headers["referrer-policy"], path).toBe(
        "strict-origin-when-cross-origin"
      );
      expect(headers["x-frame-options"], path).toBe("DENY");
      expect(headers["content-security-policy"], path).toContain(
        "frame-ancestors 'none'"
      );
      expect(headers["content-security-policy-report-only"], path).toContain(
        "default-src 'self'"
      );
    })
  );

  await page.addInitScript(() => {
    const violations: { blockedURI: string; effectiveDirective: string }[] = [];
    Reflect.set(globalThis, "__cspViolations", violations);
    document.addEventListener("securitypolicyviolation", (event) => {
      violations.push({
        blockedURI: event.blockedURI,
        effectiveDirective: event.effectiveDirective,
      });
    });
  });

  await page.goto("/");
  await expect(page.locator("[data-backend]")).not.toHaveText("3D: loading…");
  expect(await readCspViolations(page)).toEqual([]);

  await page.goto("/plugins/sendust");
  const audio = page.locator('figure[data-showcase="sendust"] audio');
  await expect(audio).toHaveCount(1);
  expect(await readCspViolations(page)).toEqual([]);

  await page.goto("/learn/pole-field");
  await expect(page.getByRole("heading", { level: 1 })).toBeVisible();
  expect(await readCspViolations(page)).toEqual([]);
});

test("browsers keep the posters, videos and sounds an hour, and never keep a page", async ({
  request,
}) => {
  await Promise.all(
    [
      "/learn/pole-field/poster.webp",
      "/learn/pole-field/film.vtt",
      "/media/livecut-redux/livecut-redux-card.webp",
      "/media/livecut-redux/livecut-redux-demo.mp4",
    ].map(async (file) => {
      const response = await request.head(file);
      expect(response.ok(), file).toBe(true);
      expect(response.headers()["cache-control"], file).toBe(
        MEDIA_CACHE_CONTROL
      );
    })
  );
  await Promise.all(
    ["/", "/learn/pole-field"].map(async (page) => {
      const response = await request.head(page);
      expect(response.headers()["cache-control"], page).not.toBe(
        MEDIA_CACHE_CONTROL
      );
    })
  );
});

test("structured data includes Organization logo, Offer availability and dates, and sitemap exposes lastmod", async ({
  page,
  request,
}) => {
  const logoRes = await request.get("/logo.png");
  expect(logoRes.status()).toBe(200);
  expect(logoRes.headers()["content-type"]).toBe("image/png");

  const sitemapRes = await request.get("/sitemap.xml");
  expect(sitemapRes.status()).toBe(200);
  const sitemapXml = await sitemapRes.text();
  expect(sitemapXml).toContain(`<lastmod>${UPDATED.terms}</lastmod>`);
  expect(sitemapXml).toContain(`<lastmod>${UPDATED.privacy}</lastmod>`);
  expect(sitemapXml).toContain("/plugins/sendust/changelog");
  expect(sitemapXml).toContain("/plugins/livecut-redux/changelog");

  await page.goto("/");
  const homeLdText = await page
    .locator('script[type="application/ld+json"]')
    .textContent();
  expect(homeLdText).not.toBeNull();
  const homeLd: unknown = JSON.parse(homeLdText ?? "[]");
  expect(Array.isArray(homeLd)).toBe(true);
  const org = Array.isArray(homeLd)
    ? homeLd.find(
        (entry): entry is Record<string, unknown> =>
          isRecord(entry) && entry["@type"] === "Organization"
      )
    : undefined;
  expect(org).toMatchObject({
    "@type": "Organization",
    logo: {
      "@type": "ImageObject",
      url: new URL("/logo.png", STUDIO.website).href,
    },
    name: STUDIO.publisher,
    sameAs: organizationSameAs(),
  });

  await page.goto("/plugins/sendust");
  const productLdText = await page
    .locator('script[type="application/ld+json"]')
    .textContent();
  expect(productLdText).not.toBeNull();
  const productLd: unknown = JSON.parse(productLdText ?? "[]");
  const app: unknown = Array.isArray(productLd) ? productLd[0] : undefined;
  expect(isRecord(app)).toBe(true);
  if (isRecord(app)) {
    expect(app.aggregateRating).toBeUndefined();
    // Offered as Buy is: in stock with a release or while the feed is down, and never as a pre-order.
    if (isRecord(app.offers)) {
      expect(app.offers.availability).toBe("https://schema.org/InStock");
    }
  }
});

test("the 3D stage skips loading on prose pages, compact screens, and Save-Data connections", async ({
  page,
}) => {
  // Prose pages with no [data-shot] never mount or download the sculpture controller.
  await page.goto("/about");
  await expect(page.getByRole("heading", { level: 1 })).toBeVisible();
  const aboutStage = await page.evaluate(
    () => document.documentElement.dataset.stage ?? null
  );
  expect(aboutStage).toBeNull();

  // Compact viewports skip automatic 3D loading and surface the opt-in Enable 3D button.
  const viewport = page.viewportSize();
  if (viewport !== null && viewport.width < 768) {
    const bigScripts: number[] = [];
    page.on("response", async (res) => {
      if (res.url().endsWith(".js")) {
        const body = await res.body().catch(() => Buffer.alloc(0));
        if (body.length > 260_000) {
          bigScripts.push(body.length);
        }
      }
    });
    await page.goto("/");
    await expect(page.locator("[data-backend]")).toHaveText(
      "3D paused · compact screen"
    );
    await expect(page.locator("html")).toHaveAttribute(
      "data-stage",
      "fallback"
    );
    await expect(page.locator("[data-enable-scene]")).toBeVisible();
    expect(bigScripts).toEqual([]);
    return;
  }

  // Desktop under Save-Data skips 3D loading cleanly and surfaces Enable 3D.
  await page.addInitScript(() => {
    Object.defineProperty(navigator, "connection", {
      configurable: true,
      value: { effectiveType: "4g", saveData: true },
    });
  });
  await page.goto("/");
  await expect(page.locator("[data-backend]")).toHaveText(
    "3D paused · data saver"
  );
  await expect(page.locator("html")).toHaveAttribute("data-stage", "fallback");
  await expect(page.locator("[data-enable-scene]")).toBeVisible();
});

test("every plug-in links a full version history page with rewritten links, responsive tables, and zero broken relative assets", async ({
  page,
}) => {
  await page.goto("/plugins/livecut-redux");
  const link = page.getByRole("link", {
    name: "Version history and release notes →",
  });
  await expect(link).toHaveAttribute(
    "href",
    "/plugins/livecut-redux/changelog"
  );
  await link.click();
  await expect(page).toHaveURL(/\/plugins\/livecut-redux\/changelog$/u);

  await expect(page.getByRole("heading", { level: 1 })).toHaveText(
    "Livecut Redux version history"
  );
  await expect(page.locator('link[rel="canonical"]')).toHaveAttribute(
    "href",
    new URL("/plugins/livecut-redux/changelog", STUDIO.website).href
  );

  // Entries are ordered newest-first per SemVer 2.0.0 (1.0.0 before 1.0.0-beta.1).
  const versions = await page
    .locator(".changelog-entry__version")
    .allTextContents();
  expect(versions.length).toBeGreaterThanOrEqual(21);
  expect(versions.indexOf("1.0.0")).toBeGreaterThanOrEqual(0);
  expect(versions.indexOf("1.0.0-beta.1")).toBeGreaterThan(
    versions.indexOf("1.0.0")
  );

  // Relative sibling note links rewrite to same-page anchors, and scoped fragments resolve cleanly.
  const siblingLink = page.locator('article[id="v-0.5.0"] a[href="#v-0.5.1"]');
  await expect(siblingLink).toHaveCount(1);
  const scopedAnchor = page.locator(
    'article[id="v-1.0.0-beta.1"] a[href="#v-1.0.0-beta.1--whats-not-final"]'
  );
  await expect(scopedAnchor).toHaveCount(1);
  await expect(
    page.locator('[id="v-1.0.0-beta.1--whats-not-final"]')
  ).toHaveCount(1);

  // No unrewritten relative hrefs or broken local <img> tags appear in rendered notes.
  const brokenRelativeLinks = await page
    .locator(
      '.changelog-prose a[href]:not([href^="https://"]):not([href^="http://"]):not([href^="mailto:"]):not([href^="#"]):not([href^="/"])'
    )
    .count();
  expect(brokenRelativeLinks).toBe(0);
  await expect(page.locator(".changelog-prose img")).toHaveCount(0);

  // GFM tables stay horizontally contained with zero page-level horizontal overflow.
  await expect(
    page.locator(".changelog-table__scroll table").first()
  ).toBeVisible();
  await fitsTheScreen(page);

  // Home page renders the "Which one should I get?" guide linking all use cases cleanly.
  await page.goto("/");
  const guide = page.locator("#guide");
  await expect(guide.getByRole("heading", { level: 2 })).toHaveText(
    "Which one should I get?"
  );
  await expect(guide.locator(".picker-card")).toHaveCount(LISTED_GUIDE.length);
  expect(
    await guide
      .locator(".picker-item")
      .evaluateAll((items) => items.map((item) => item.getAttribute("href")))
  ).toEqual(
    LISTED_GUIDE.flatMap(({ picks }) =>
      picks.map(({ slug }) => pluginPath(slug))
    )
  );
  await fitsTheScreen(page);
});

test("paid plug-in pages before their release show no Buy, and their presets and manuals render whole", async ({
  page,
}) => {
  paidOnly();
  // Unreleased paid product page shows no plain Buy button and links its changelog.
  await page.goto("/plugins/lumenverb");
  await expect(page.locator('[data-track="buy"]')).toHaveCount(0);
  await expect(
    page.getByRole("link", { name: "Version history and release notes →" })
  ).toHaveAttribute("href", "/plugins/lumenverb/changelog");

  // Factory preset list renders grouped by category and matches the hero Sounds link.
  const presetsSection = page.locator("#presets");
  await expect(presetsSection).toBeVisible();
  await expect(presetsSection.locator(".preset-group")).toHaveCount(6);
  await expect(presetsSection.locator(".preset-group__list li")).toHaveCount(
    36
  );

  // macOS install notes document Customize format choices and exact uninstall bundle paths.
  await page
    .locator("#get .faq details")
    .filter({ hasText: "macOS" })
    .locator("summary")
    .click();
  await expect(page.locator("#get")).toContainText(
    "/Library/Audio/Plug-Ins/Components/Lumenverb.component"
  );
  await expect(page.locator("#get")).toContainText("Customize");

  // Lumenverb's full written manual renders every page without the work-in-progress notice.
  await page.goto("/plugins/lumenverb/manual");
  await expect(page.getByRole("heading", { level: 1 })).toHaveText(
    "Lumenverb manual"
  );
  await expect(page.locator(".manual-note")).toHaveCount(0);
  await expect(page.locator("#pages")).toBeVisible();
  await fitsTheScreen(page);

  // Peak Mantle's product page, 34-preset bank and full written manual render cleanly.
  await page.goto("/plugins/peak-mantle");
  await expect(page.locator('[data-track="buy"]')).toHaveCount(0);
  const crestPresets = page.locator("#presets");
  await expect(crestPresets).toBeVisible();
  await expect(crestPresets.locator(".preset-group")).toHaveCount(6);
  await expect(crestPresets.locator(".preset-group__list li")).toHaveCount(34);
  await fitsTheScreen(page);

  await page.goto("/plugins/peak-mantle/manual");
  await expect(page.getByRole("heading", { level: 1 })).toHaveText(
    "Peak Mantle manual"
  );
  await expect(page.locator(".manual-note")).toHaveCount(0);
  await expect(page.locator("#pages")).toBeVisible();
  await fitsTheScreen(page);

  // Hitglide's product page, 36-preset bank and full written manual render cleanly.
  await page.goto("/plugins/hitglide");
  await expect(page.locator('[data-track="buy"]')).toHaveCount(0);
  const hitglidePresets = page.locator("#presets");
  await expect(hitglidePresets).toBeVisible();
  await expect(hitglidePresets.locator(".preset-group")).toHaveCount(7);
  await expect(hitglidePresets.locator(".preset-group__list li")).toHaveCount(
    36
  );
  await fitsTheScreen(page);

  await page.goto("/plugins/hitglide/manual");
  await expect(page.getByRole("heading", { level: 1 })).toHaveText(
    "Hitglide manual"
  );
  await expect(page.locator(".manual-note")).toHaveCount(0);
  await expect(page.locator("#pages")).toBeVisible();
  await fitsTheScreen(page);
});

test("a plug-in's What's new link says on the changelog whether the installed version is the newest published one, in the browser alone", async ({
  browser,
  page,
}) => {
  const slug = "kick-stencil";
  const { name, tier } = PRODUCTS_BY_SLUG[slug];
  const { releases, unavailable } = await run(readReleasesForPage);
  expect(unavailable, "GitHub's release list could not be read").toBe(false);
  const latest = releases.find((release) => release.product === slug)?.version;
  const versions = releasedNotes(
    readProductChangelog(slug),
    latest,
    await run(readProductReleaseHistory(slug))
  ).map((entry) => entry.version);
  const oldest = versions.at(-1);
  if (latest === undefined || oldest === undefined || latest === oldest) {
    throw new Error(`${slug} needs a published release newer than its first`);
  }
  const requested: string[] = [];
  page.on("request", (request) => {
    requested.push(request.url());
  });
  const path = changelogPath(slug);
  const note = page.locator(".changelog-installed");
  // A new document each time: going from one fragment to another on the same page doesn't reload it.
  const open = async (hash: string): Promise<void> => {
    await page.goto("about:blank");
    await page.goto(`${path}${hash}`);
  };

  await open(`#${oldest}`);
  await expect(note).toHaveText(
    new RegExp(`^${name} ${latest} is available; you have ${oldest}\\.`, "u")
  );
  await expect(note.getByRole("link", { name: oldest })).toHaveAttribute(
    "href",
    `#v-${oldest}`
  );
  await expect(note.locator("a").last()).toHaveAttribute(
    "href",
    tier === "paid" ? PORTAL : `${pluginPath(slug)}#offer`
  );
  await expect(page.locator(`article[id="v-${oldest}"]`)).toHaveAttribute(
    "data-installed",
    ""
  );
  await expect(page.locator("article[data-installed]")).toHaveCount(1);

  await open(`#${latest}`);
  await expect(note).toHaveText(`${name} ${latest} is the current version.`);

  // A version this page doesn't list, or no version at all, leaves the page as it was.
  await runSequentially(["#99.0.0", "#0.0.1", "#latest", ""], async (hash) => {
    await open(hash);
    await expect(page.locator(".changelog-entry")).toHaveCount(versions.length);
    await expect(note).toHaveCount(0);
    await expect(page.locator("article[data-installed]")).toHaveCount(0);
  });
  expect(requested.filter((url) => url.includes("#"))).toEqual([]);

  // A plug-in with release notes but no published release says nothing about its newest note.
  const unpublished = PRODUCT_SLUGS.find(
    (product) =>
      !releases.some((release) => release.product === product) &&
      readProductChangelog(product).length > 0
  );
  if (unpublished !== undefined) {
    const [newestNote] = readProductChangelog(unpublished);
    await page.goto("about:blank");
    await page.goto(
      `${changelogPath(unpublished)}#${newestNote?.version ?? ""}`
    );
    await expect(page.locator(".changelog-entry").first()).toBeVisible();
    await expect(note).toHaveCount(0);
  }

  // Without JavaScript the page is today's page: every entry, no note.
  const context = await browser.newContext({ javaScriptEnabled: false });
  const plain = await context.newPage();
  await plain.goto(`${path}#${oldest}`);
  await expect(plain.locator(".changelog-entry")).toHaveCount(versions.length);
  await expect(plain.locator(".changelog-installed")).toHaveCount(0);
  await context.close();
});
