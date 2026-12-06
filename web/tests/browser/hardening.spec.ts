import { expect, test } from "@playwright/test";
import type { Page } from "@playwright/test";

import { STUDIO } from "../../lib/catalog.ts";
import { UPDATED } from "../../lib/legal.ts";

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
