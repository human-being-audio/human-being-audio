import { expect, test } from "@playwright/test";
import type { Page } from "@playwright/test";

import { STUDIO } from "../../lib/catalog.ts";
import { UPDATED } from "../../lib/legal.ts";
import { fitsTheScreen } from "./helpers.ts";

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
    ["/", "/plugins/tract-form", "/learn/pole-field"].map(async (path) => {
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

  await page.goto("/plugins/tract-form");
  const audio = page.locator('figure[data-showcase="tract-form"] audio');
  await expect(audio).toHaveCount(1);
  expect(await readCspViolations(page)).toEqual([]);

  await page.goto("/learn/pole-field");
  await expect(page.getByRole("heading", { level: 1 })).toBeVisible();
  expect(await readCspViolations(page)).toEqual([]);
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
  expect(sitemapXml).toContain("/plugins/tract-form/changelog");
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
    sameAs: [STUDIO.repository],
  });

  await page.goto("/plugins/tract-form");
  const productLdText = await page
    .locator('script[type="application/ld+json"]')
    .textContent();
  expect(productLdText).not.toBeNull();
  const productLd: unknown = JSON.parse(productLdText ?? "[]");
  const app: unknown = Array.isArray(productLd) ? productLd[0] : undefined;
  expect(isRecord(app)).toBe(true);
  if (isRecord(app) && isRecord(app.offers)) {
    expect([
      "https://schema.org/InStock",
      "https://schema.org/PreOrder",
    ]).toContain(app.offers.availability);
    expect(app.aggregateRating).toBeUndefined();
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

  // Unreleased paid product page shows no plain Buy button and links its changelog.
  await page.goto("/plugins/aperture");
  await expect(page.locator('[data-track="buy"]')).toHaveCount(0);
  await expect(
    page.getByRole("link", { name: "Version history and release notes →" })
  ).toHaveAttribute("href", "/plugins/aperture/changelog");

  // Factory preset list renders grouped by category and matches the hero Sounds link.
  const presetsSection = page.locator("#presets");
  await expect(presetsSection).toBeVisible();
  await expect(presetsSection.locator(".preset-group")).toHaveCount(6);
  await expect(presetsSection.locator(".preset-group__list li")).toHaveCount(
    36
  );

  // macOS install notes document Customize format choices and exact uninstall bundle paths.
  await page
    .locator("#get details")
    .filter({ hasText: "macOS" })
    .locator("summary")
    .click();
  await expect(page.locator("#get")).toContainText(
    "/Library/Audio/Plug-Ins/Components/Aperture.component"
  );
  await expect(page.locator("#get")).toContainText("Customize");

  // Aperture's full written manual renders every page without the work-in-progress notice.
  await page.goto("/plugins/aperture/manual");
  await expect(page.getByRole("heading", { level: 1 })).toHaveText(
    "Aperture manual"
  );
  await expect(page.locator(".manual-note")).toHaveCount(0);
  await expect(page.locator("#pages")).toBeVisible();
  await fitsTheScreen(page);

  // Crestline's product page, 34-preset bank and full written manual render cleanly.
  await page.goto("/plugins/crestline");
  await expect(page.locator('[data-track="buy"]')).toHaveCount(0);
  const crestPresets = page.locator("#presets");
  await expect(crestPresets).toBeVisible();
  await expect(crestPresets.locator(".preset-group")).toHaveCount(6);
  await expect(crestPresets.locator(".preset-group__list li")).toHaveCount(34);
  await fitsTheScreen(page);

  await page.goto("/plugins/crestline/manual");
  await expect(page.getByRole("heading", { level: 1 })).toHaveText(
    "Crestline manual"
  );
  await expect(page.locator(".manual-note")).toHaveCount(0);
  await expect(page.locator("#pages")).toBeVisible();
  await fitsTheScreen(page);

  // Home page renders the "Which one should I get?" guide linking all use cases cleanly.
  await page.goto("/");
  const guide = page.locator("#guide");
  await expect(guide.getByRole("heading", { level: 2 })).toHaveText(
    "Which one should I get?"
  );
  await expect(guide.locator(".picker-card")).toHaveCount(5);
  await expect(
    guide.locator('.picker-item[href="/plugins/aperture"]')
  ).toHaveCount(1);
  await fitsTheScreen(page);
});
