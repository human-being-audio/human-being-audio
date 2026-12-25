import { expect, test } from "@playwright/test";

import { LISTED_COURSE } from "../../lib/blind-corner.ts";
import { PIPELINE_STEPS } from "../../lib/breakbone-paper.ts";
import {
  isProductSlug,
  PRODUCTS,
  PRODUCTS_BY_SLUG,
  STUDIO,
} from "../../lib/catalog.ts";
import { BUYER_COOKIE } from "../../lib/checkout.ts";
import { isCollectionStocked } from "../../lib/collections.ts";
import { FOUNDER } from "../../lib/legal.ts";
import { manualPath } from "../../lib/manuals.ts";
import {
  MAX_DESCRIPTION_LENGTH,
  MAX_TITLE_LENGTH,
} from "../../lib/metadata.ts";
import { pngPath, pressShots } from "../../lib/press.ts";
import {
  CSP_REPORT_GROUP,
  CSP_REPORT_PATH,
} from "../../lib/security-headers.ts";
import {
  ISO_DATETIME_WITH_TIMEZONE,
  pluginPath,
  softwareId,
} from "../../lib/structured-data.ts";
import { contrastOf, fitsTheScreen, runSequentially } from "./helpers.ts";

const INDEXABLE_ROUTES = [
  "/",
  "/plugins",
  "/plugins/free",
  "/plugins/effects",
  "/about",
  "/faq",
  "/support",
  "/press",
  "/privacy",
  "/terms",
  "/how-we-build",
  "/learn",
  "/learn/pole-field",
  ...(LISTED_COURSE.length > 0 ? ["/learn/blind-corner/drums"] : []),
  ...(isProductSlug("tract-form") ? ["/plugins/tract-form"] : []),
  "/plugins/livecut-redux",
];

const isRecord = (value: unknown): value is Record<string, unknown> =>
  typeof value === "object" && value !== null;

const parseJsonLd = (rawScripts: string[]): Record<string, unknown>[] => {
  const records: Record<string, unknown>[] = [];
  for (const raw of rawScripts) {
    const parsed: unknown = JSON.parse(raw);
    const items: unknown[] = Array.isArray(parsed) ? parsed : [parsed];
    for (const item of items) {
      if (isRecord(item)) {
        records.push(item);
      }
    }
  }
  return records;
};

test("every indexable route has og:image, twitter:image, short snippets, icons, manifest and CSP reporting", async ({
  page,
  request,
}) => {
  await Promise.all(
    [
      ["/favicon.ico", "image/"],
      ["/apple-icon.png", "image/png"],
      ["/manifest.webmanifest", "application/manifest+json"],
      ["/opengraph-image", "image/png"],
    ].map(async ([url, contentType]) => {
      const response = await request.get(url);
      expect(response.status(), url).toBe(200);
      expect(response.headers()["content-type"], url).toContain(contentType);
    })
  );

  // Security headers carry Reporting-Endpoints + report-uri / report-to + HSTS includeSubDomains.
  const home = await request.get("/");
  expect(home.headers()["reporting-endpoints"]).toBe(
    `${CSP_REPORT_GROUP}="${CSP_REPORT_PATH}"`
  );
  expect(home.headers()["content-security-policy-report-only"]).toContain(
    `report-uri ${CSP_REPORT_PATH}`
  );
  expect(home.headers()["content-security-policy-report-only"]).toContain(
    `report-to ${CSP_REPORT_GROUP}`
  );
  expect(home.headers()["strict-transport-security"]).toBe(
    "max-age=63072000; includeSubDomains"
  );

  // CSP reporting endpoint accepts valid reports and rejects invalid or oversized ones.
  const accepted = await request.post(CSP_REPORT_PATH, {
    data: JSON.stringify({
      "csp-report": {
        "blocked-uri": "https://example.invalid/x.js",
        "document-uri": "https://humanbeingaudio.com/about",
        "effective-directive": "script-src",
      },
    }),
    headers: { "content-type": "application/csp-report" },
  });
  expect(accepted.status()).toBe(204);
  expect(accepted.headers()["cache-control"]).toBe("no-store");

  const rejected = await request.post(CSP_REPORT_PATH, {
    data: "{invalid",
    headers: { "content-type": "application/csp-report" },
  });
  expect(rejected.status()).toBe(400);

  await runSequentially(INDEXABLE_ROUTES, async (route) => {
    await page.goto(route, { waitUntil: "domcontentloaded" });
    const title = await page.title();
    expect(title.length, `${route} title "${title}"`).toBeLessThanOrEqual(
      MAX_TITLE_LENGTH
    );
    const description = await page
      .locator('meta[name="description"]')
      .getAttribute("content");
    expect(description, `${route} meta description`).toBeTruthy();
    expect(
      description?.length ?? 0,
      `${route} description "${description}"`
    ).toBeLessThanOrEqual(MAX_DESCRIPTION_LENGTH);

    const ogImage = await page
      .locator('meta[property="og:image"]')
      .first()
      .getAttribute("content");
    expect(ogImage, `${route} og:image`).toMatch(/^https?:\/\//u);

    const twitterImage = await page
      .locator('meta[name="twitter:image"]')
      .first()
      .getAttribute("content");
    expect(twitterImage, `${route} twitter:image`).toMatch(/^https?:\/\//u);
  });
});

test("privacy discloses the checkout cookie, support covers troubleshooting and tested hosts, and changelogs carry dates", async ({
  page,
}) => {
  await page.goto("/privacy");
  await expect(page.locator("#site")).toContainText(BUYER_COOKIE);
  await expect(page.locator("#site")).toContainText("/thanks");
  await fitsTheScreen(page);

  await page.goto("/support");
  await expect(page.locator("#troubleshooting")).toBeVisible();
  await page
    .locator("#troubleshooting details")
    .filter({ hasText: "Reset Logic Pro" })
    .locator("summary")
    .click();
  await expect(page.locator("#troubleshooting")).toContainText(
    "AudioComponentRegistrar"
  );
  await page
    .locator("#troubleshooting details")
    .filter({ hasText: "SmartScreen" })
    .locator("summary")
    .click();
  await expect(page.locator("#troubleshooting")).toContainText("More info");
  await page
    .locator("#troubleshooting details")
    .filter({ hasText: "Vulkan" })
    .locator("summary")
    .click();
  await expect(page.locator("#troubleshooting")).toContainText(
    "vulkaninfo --summary"
  );
  await page
    .locator("#troubleshooting details")
    .filter({ hasText: "Where hosts look for CLAP" })
    .locator("summary")
    .click();
  await expect(page.locator("#troubleshooting")).toContainText("~/.clap");
  await expect(page.locator("#hosts")).toContainText("Ableton Live 12");
  await expect(page.locator("#hosts")).toContainText("clap-validator");
  await fitsTheScreen(page);

  await page.goto("/faq");
  await expect(page.locator("#hosts")).toContainText("Ableton Live 12");
  await expect(page.locator("#hosts")).toContainText("pluginval");
  await fitsTheScreen(page);

  await page.goto("/plugins/pole-field/changelog");
  const dated = page.locator(".changelog-entry__date");
  if ((await dated.count()) > 0) {
    await expect(dated.first()).toHaveAttribute(
      "datetime",
      /^\d{4}-\d{2}-\d{2}$/u
    );
  }
  await fitsTheScreen(page);
});

test("structured data emits clean breadcrumbs across nested routes, timezone VideoObject with Clip key moments, and downloadUrl on free plugins", async ({
  page,
}) => {
  await page.goto("/plugins");
  await expect(page.getByRole("heading", { level: 1 })).toHaveText("Plugins");
  await expect(page.locator(".card")).toHaveCount(PRODUCTS.length);
  const pluginsRecords = parseJsonLd(
    await page.locator('script[type="application/ld+json"]').allTextContents()
  );
  expect(
    pluginsRecords.find((r) => r["@type"] === "BreadcrumbList")?.itemListElement
  ).toEqual([
    {
      "@type": "ListItem",
      item: new URL("/", STUDIO.website).href,
      name: "Home",
      position: 1,
    },
    {
      "@type": "ListItem",
      item: new URL("/plugins", STUDIO.website).href,
      name: "Plugins",
      position: 2,
    },
  ]);

  await page.goto("/plugins/livecut-redux");
  const freeRecords = parseJsonLd(
    await page.locator('script[type="application/ld+json"]').allTextContents()
  );
  const crumbs = freeRecords.find((r) => r["@type"] === "BreadcrumbList");
  expect(crumbs?.itemListElement).toEqual([
    {
      "@type": "ListItem",
      item: new URL("/", STUDIO.website).href,
      name: "Home",
      position: 1,
    },
    {
      "@type": "ListItem",
      item: new URL("/plugins", STUDIO.website).href,
      name: "Plugins",
      position: 2,
    },
    {
      "@type": "ListItem",
      item: new URL("/plugins/livecut-redux", STUDIO.website).href,
      name: "Livecut Redux",
      position: 3,
    },
  ]);

  const video = freeRecords.find((r) => r["@type"] === "VideoObject");
  expect(video?.contentUrl).toContain("/media/livecut-redux/");
  expect(video?.duration).toBe("PT1M29S");
  expect(video?.inLanguage).toBe("en");
  expect(video?.uploadDate).toMatch(ISO_DATETIME_WITH_TIMEZONE);
  expect(video?.hasPart).toHaveLength(7);

  const app = freeRecords.find((r) => r["@type"] === "SoftwareApplication");
  if (typeof app?.softwareVersion === "string") {
    expect(app.downloadUrl).toContain("/releases/tag/livecut-redux/");
  }

  await page.goto("/learn/pole-field");
  const lessonRecords = parseJsonLd(
    await page.locator('script[type="application/ld+json"]').allTextContents()
  );
  const lessonVideo = lessonRecords.find((r) => r["@type"] === "VideoObject");
  expect(lessonVideo?.contentUrl).toBe(
    new URL("/learn/pole-field/film.mp4", STUDIO.website).href
  );
  expect(lessonVideo?.duration).toBe("PT39S");
  expect(lessonVideo?.uploadDate).toMatch(ISO_DATETIME_WITH_TIMEZONE);
  expect(
    lessonRecords.find((r) => r["@type"] === "BreadcrumbList")?.itemListElement
  ).toEqual([
    {
      "@type": "ListItem",
      item: new URL("/", STUDIO.website).href,
      name: "Home",
      position: 1,
    },
    {
      "@type": "ListItem",
      item: new URL("/learn", STUDIO.website).href,
      name: "Field Guides",
      position: 2,
    },
    {
      "@type": "ListItem",
      item: new URL("/learn/pole-field", STUDIO.website).href,
      name: "Make one note talk",
      position: 3,
    },
  ]);
});

test("manual and changelog pages emit BreadcrumbList, /learn/blind-corner redirects, and press PNG routes emit noindex + canonical Link", async ({
  page,
  request,
}) => {
  await page.goto("/plugins/livecut-redux/manual");
  const manualRecords = parseJsonLd(
    await page.locator('script[type="application/ld+json"]').allTextContents()
  );
  expect(
    manualRecords.find((r) => r["@type"] === "BreadcrumbList")?.itemListElement
  ).toEqual([
    {
      "@type": "ListItem",
      item: new URL("/", STUDIO.website).href,
      name: "Home",
      position: 1,
    },
    {
      "@type": "ListItem",
      item: new URL("/plugins", STUDIO.website).href,
      name: "Plugins",
      position: 2,
    },
    {
      "@type": "ListItem",
      item: new URL("/plugins/livecut-redux", STUDIO.website).href,
      name: "Livecut Redux",
      position: 3,
    },
    {
      "@type": "ListItem",
      item: new URL("/plugins/livecut-redux/manual", STUDIO.website).href,
      name: "Manual",
      position: 4,
    },
  ]);

  await page.goto("/plugins/livecut-redux/changelog");
  const changelogRecords = parseJsonLd(
    await page.locator('script[type="application/ld+json"]').allTextContents()
  );
  expect(
    changelogRecords.find((r) => r["@type"] === "BreadcrumbList")
      ?.itemListElement
  ).toEqual([
    {
      "@type": "ListItem",
      item: new URL("/", STUDIO.website).href,
      name: "Home",
      position: 1,
    },
    {
      "@type": "ListItem",
      item: new URL("/plugins", STUDIO.website).href,
      name: "Plugins",
      position: 2,
    },
    {
      "@type": "ListItem",
      item: new URL("/plugins/livecut-redux", STUDIO.website).href,
      name: "Livecut Redux",
      position: 3,
    },
    {
      "@type": "ListItem",
      item: new URL("/plugins/livecut-redux/changelog", STUDIO.website).href,
      name: "Version history",
      position: 4,
    },
  ]);

  const bcRedirect = await request.get("/learn/blind-corner", {
    maxRedirects: 0,
  });
  expect(bcRedirect.status()).toBe(307);
  expect(bcRedirect.headers().location).toMatch(/\/learn#blind-corner$/u);

  const [leadShot] = pressShots("kick-stencil");
  expect(leadShot).toBeDefined();
  if (leadShot !== undefined) {
    const pngRes = await request.head(pngPath("kick-stencil", leadShot));
    expect(pngRes.status()).toBe(200);
    expect(pngRes.headers()["x-robots-tag"]).toBe("noindex, noimageindex");
    expect(pngRes.headers().link).toBe(
      `<${new URL(leadShot.src, STUDIO.website).href}>; rel="canonical"`
    );
  }
});

test("structured data emits VideoObject on Blind Corner's films", async ({
  page,
}) => {
  test.skip(
    LISTED_COURSE.length === 0,
    "Blind Corner plays plug-ins lib/listing.ts hides"
  );
  await page.goto("/learn/blind-corner/drums");
  const bcScripts = await page
    .locator('script[type="application/ld+json"]')
    .allTextContents();
  const bcVideo = parseJsonLd(bcScripts).find(
    (r) => r["@type"] === "VideoObject"
  );
  expect(bcVideo?.contentUrl).toBe(
    new URL("/learn/blind-corner/05/film.mp4", STUDIO.website).href
  );
  expect(bcVideo?.duration).toBe("PT56S");
});

// Light mode's hardest accent is cyan: the listed plug-in nearest hue 180. Afterbar, which is free,
// is always listed.
const CYAN =
  PRODUCTS.toSorted((a, b) => Math.abs(a.hue - 180) - Math.abs(b.hue - 180)).at(
    0
  ) ?? PRODUCTS_BY_SLUG.afterbar;

test("selected accent chips meet WCAG AA 4.5:1 contrast in light mode", async ({
  page,
}) => {
  await page.emulateMedia({ colorScheme: "light" });
  await page.goto(pluginPath(CYAN.slug));
  expect(
    await contrastOf(page.locator(".requirements__tabs .chip").first()),
    `light-mode selected chip contrast on ${CYAN.slug} (hue ${String(CYAN.hue)})`
  ).toBeGreaterThanOrEqual(4.5);
});

for (const colorScheme of ["light", "dark"] as const) {
  test(`the showcase deck's selected clip reads at 4.5:1 in every plug-in's hue, ${colorScheme}`, async ({
    page,
  }) => {
    await page.emulateMedia({ colorScheme, reducedMotion: "reduce" });
    await page.goto(pluginPath("livecut-redux"));
    // A row's colours fade to a new hue: measure where they end.
    await page.addStyleTag({ content: "* { transition: none !important }" });
    const deck = page.locator(".showcase");
    const selected = deck.locator('.showcase__track[aria-current="true"]');
    await expect(selected).toHaveCount(1);
    await runSequentially(
      [...new Set(PRODUCTS.map(({ hue }) => hue))],
      async (hue) => {
        await deck.evaluate((element, value) => {
          element.style.setProperty("--hue", String(value));
        }, hue);
        await runSequentially(
          [
            ".showcase__track-title",
            ".showcase__track-sub",
            ".showcase__track-dur",
          ],
          async (text) => {
            expect(
              await contrastOf(selected.locator(text)),
              `${text} in hue ${hue}`
            ).toBeGreaterThanOrEqual(4.5);
          }
        );
      }
    );
  });

  test(`the Breakbone paper's stem tags read at 4.5:1, ${colorScheme}`, async ({
    page,
  }) => {
    await page.emulateMedia({ colorScheme, reducedMotion: "reduce" });
    await page.goto("/research/breakbone");
    const readable = async (where: string): Promise<void> => {
      const tags = page.locator(`${where} .codex-stem-tag`);
      await expect(tags).toHaveCount(8);
      await runSequentially(await tags.all(), async (tag) => {
        expect(
          await contrastOf(tag),
          `${(await tag.textContent()) ?? ""} in ${where}`
        ).toBeGreaterThanOrEqual(4.5);
      });
    };
    await readable(".codex-stems-grid");
    await page.getByRole("button", { name: /8 s Long-Form/u }).click();
    await readable(".codex-compare-grid");
  });
}

test("the Breakbone pipeline is one tab stop, and arrows, Home and End move through its stages", async ({
  page,
}) => {
  await page.goto("/research/breakbone");
  const list = page.getByRole("tablist", { name: "Breakbone pipeline stages" });
  const tabs = list.getByRole("tab");
  const count = PIPELINE_STEPS.length;
  await expect(tabs).toHaveCount(count);
  const isAt = async (index: number): Promise<void> => {
    const tab = tabs.nth(index);
    await expect(tab).toBeFocused();
    await expect(tab).toHaveAttribute("aria-selected", "true");
    await expect(list.locator('[tabindex="0"]')).toHaveCount(1);
    await expect(tab).toHaveAttribute("tabindex", "0");
    await expect(
      page.getByRole("tabpanel", { name: PIPELINE_STEPS[index]?.title })
    ).toContainText(PIPELINE_STEPS[index]?.detail ?? "");
  };
  // Every tab names a panel that is on the page.
  await runSequentially(await tabs.all(), async (tab) => {
    const panel = (await tab.getAttribute("aria-controls")) ?? "";
    await expect(page.locator(`#${panel}`)).toHaveCount(1);
  });
  await tabs.first().focus();
  await isAt(0);
  await runSequentially(
    [
      ["ArrowRight", 1],
      ["ArrowLeft", 0],
      ["ArrowLeft", count - 1],
      ["ArrowRight", 0],
      ["End", count - 1],
      ["Home", 0],
    ] as const,
    async ([key, index]) => {
      await page.keyboard.press(key);
      await isAt(index);
    }
  );
  await tabs.nth(2).click();
  await isAt(2);
  await page.keyboard.press("Tab");
  await expect(list.locator(":focus")).toHaveCount(0);
});

test("a plugin page names its canonical address and the sitemap exposes video and image extensions", async ({
  page,
  request,
}) => {
  await page.goto("/plugins/kick-stencil");
  await expect(page.locator('link[rel="canonical"]')).toHaveAttribute(
    "href",
    new URL("/plugins/kick-stencil", STUDIO.website).href
  );

  const sitemapRes = await request.get("/sitemap.xml");
  const sitemap = await sitemapRes.text();
  expect(sitemap).toContain("/plugins/kick-stencil");
  expect(sitemap).toContain("/plugins/sendust");
  expect(sitemap).toContain("<video:video>");
  expect(sitemap).toContain("<image:image>");
});

test("expanded Schema.org types render on home, product, manual, FAQ, support, about and Field Guide routes", async ({
  page,
}) => {
  const readTypes = async (
    route: string
  ): Promise<Record<string, unknown>[]> => {
    await page.goto(route, { waitUntil: "domcontentloaded" });
    return parseJsonLd(
      await page.locator('script[type="application/ld+json"]').allTextContents()
    );
  };

  const home = await readTypes("/");
  expect(home.find((r) => r["@type"] === "WebSite")).toMatchObject({
    alternateName: "HBA",
  });
  expect(home.find((r) => r["@type"] === "Organization")).toMatchObject({
    founder: { "@type": "Person", name: FOUNDER },
  });

  const livecut = await readTypes("/plugins/livecut-redux");
  const app = livecut.find((r) => r["@type"] === "SoftwareApplication");
  expect(app).toMatchObject({
    "@id": softwareId("livecut-redux"),
    releaseNotes: new URL("/plugins/livecut-redux/changelog", STUDIO.website)
      .href,
    softwareHelp: {
      "@type": "CreativeWork",
      url: new URL("/plugins/livecut-redux/manual", STUDIO.website).href,
    },
  });
  expect(Array.isArray(app?.featureList)).toBe(true);
  expect(Array.isArray(app?.screenshot)).toBe(true);

  const manual = await readTypes("/plugins/livecut-redux/manual");
  expect(manual.find((r) => r["@type"] === "TechArticle")).toMatchObject({
    about: { "@id": softwareId("livecut-redux") },
  });

  const faq = await readTypes("/faq");
  const faqPage = faq.find((r) => r["@type"] === "FAQPage");
  expect(Array.isArray(faqPage?.mainEntity)).toBe(true);

  const support = await readTypes("/support");
  expect(support.find((r) => r["@type"] === "ContactPage")).toBeDefined();
  expect(support.find((r) => r["@type"] === "FAQPage")).toBeDefined();

  const about = await readTypes("/about");
  expect(about.find((r) => r["@type"] === "AboutPage")).toMatchObject({
    author: { "@type": "Person", name: FOUNDER },
  });

  const build = await readTypes("/how-we-build");
  expect(build.find((r) => r["@type"] === "AboutPage")).toBeDefined();

  const learn = await readTypes("/learn");
  expect(learn.find((r) => r["@type"] === "CollectionPage")).toBeDefined();

  const guide = await readTypes("/learn/pole-field");
  expect(guide.find((r) => r["@type"] === "LearningResource")).toBeDefined();
});

test("free plugins surface Free in titles, product descriptions name Linux, and manual and Field Guide snippets are tailored", async ({
  page,
}) => {
  await runSequentially(
    ["/plugins/livecut-redux", "/plugins/kick-stencil", "/plugins/sendust"],
    async (route) => {
      await page.goto(route, { waitUntil: "domcontentloaded" });
      expect(await page.title(), route).toContain("Free");
      const description = await page
        .locator('meta[name="description"]')
        .getAttribute("content");
      expect(description, route).toContain("macOS, Windows & Linux");
    }
  );

  await page.goto("/plugins/sendust/manual", { waitUntil: "domcontentloaded" });
  const sendustManual = await page
    .locator('meta[name="description"]')
    .getAttribute("content");
  await page.goto("/plugins/kick-stencil/manual", {
    waitUntil: "domcontentloaded",
  });
  const kickManual = await page
    .locator('meta[name="description"]')
    .getAttribute("content");
  expect(sendustManual).toContain("Sendust");
  expect(kickManual).toContain("Kick Stencil");
  expect(sendustManual).not.toBe(kickManual);

  await page.goto("/learn/pole-field", { waitUntil: "domcontentloaded" });
  const guideDesc = await page
    .locator('meta[name="description"]')
    .getAttribute("content");
  expect(guideDesc).toContain("Z-plane");
  expect(guideDesc?.length ?? 0).toBeGreaterThanOrEqual(120);
  expect(guideDesc?.length ?? 0).toBeLessThanOrEqual(MAX_DESCRIPTION_LENGTH);
});

test("collection hubs render statically with CollectionPage JSON-LD and unstocked shelves return 404", async ({
  page,
  request,
}) => {
  await page.goto("/plugins/free");
  await expect(page.getByRole("heading", { level: 1 })).toHaveText(
    "Free audio plugins"
  );
  await expect(page.locator('link[rel="canonical"]')).toHaveAttribute(
    "href",
    new URL("/plugins/free", STUDIO.website).href
  );
  const freeProducts = PRODUCTS.filter((p) => p.tier === "free");
  await expect(page.locator(".card[data-plugin]")).toHaveCount(
    freeProducts.length
  );
  await expect(page.locator(".card.card--with-links.plugin")).toHaveCount(
    freeProducts.length
  );
  await expect(page.getByRole("link", { name: "Plugin page →" })).toHaveCount(
    0
  );
  const freeRecords = parseJsonLd(
    await page.locator('script[type="application/ld+json"]').allTextContents()
  );
  expect(
    freeRecords.find((r) => r["@type"] === "CollectionPage")
  ).toBeDefined();
  expect(
    freeRecords.find((r) => r["@type"] === "BreadcrumbList")?.itemListElement
  ).toHaveLength(3);
  await fitsTheScreen(page);

  // Clicking the card image opens the PDP via the stretched .card__link overlay, while the footer
  // Manual link still routes directly to the manual.
  const [firstFree] = freeProducts;
  if (firstFree !== undefined) {
    const firstCard = page.locator(`.card[data-plugin="${firstFree.slug}"]`);
    await firstCard.click({ position: { x: 40, y: 40 } });
    await expect(page).toHaveURL(
      new RegExp(`${pluginPath(firstFree.slug)}$`, "u")
    );
    await page.goto("/plugins/free");
    await firstCard
      .locator(".card__foot")
      .getByRole("link", { name: "Manual →" })
      .click();
    await expect(page).toHaveURL(
      new RegExp(`${manualPath(firstFree.slug)}$`, "u")
    );
  }

  // /plugins uses one collection chip bar (no duplicate .filter) and the same shared card component.
  await page.goto("/plugins");
  await expect(page.locator(".collection-nav")).toHaveCount(1);
  await expect(page.locator(".filter")).toHaveCount(0);
  await expect(page.locator(".card.card--with-links.plugin")).toHaveCount(
    PRODUCTS.length
  );
  await fitsTheScreen(page);

  await page.goto("/plugins/effects");
  await expect(page.getByRole("heading", { level: 1 })).toHaveText(
    "Effect plugins"
  );
  await fitsTheScreen(page);

  const synthsRes = await request.get("/plugins/synths");
  expect(synthsRes.status()).toBe(isCollectionStocked("synths") ? 200 : 404);

  const sitemapRes = await request.get("/sitemap.xml");
  const sitemap = await sitemapRes.text();
  expect(sitemap).toContain("/plugins/free");
  expect(sitemap).toContain("/plugins/effects");
  if (!isCollectionStocked("synths")) {
    expect(sitemap).not.toContain("/plugins/synths");
  }
});

test("related plugins, heading outlines, card alt text, og:locale, editorial og:type and Atom feed autodiscovery hold", async ({
  page,
}) => {
  await page.goto("/");
  const firstH2 = await page.locator("h2").first().textContent();
  expect(firstH2?.trim()).not.toBe("Sculpture controls");
  const cardAlts = await page
    .locator(".card img.card__shot")
    .evaluateAll((imgs) => imgs.map((img) => img.getAttribute("alt") ?? ""));
  expect(cardAlts.length).toBe(PRODUCTS.length);
  expect(cardAlts.every((alt) => alt.includes("plugin interface"))).toBe(true);
  await expect(page.locator('meta[property="og:locale"]')).toHaveAttribute(
    "content",
    "en_US"
  );
  await expect(
    page.locator('link[rel="alternate"][type="application/atom+xml"]')
  ).toHaveAttribute("href", `${STUDIO.repository}/releases.atom`);

  await page.goto("/learn");
  await expect(page.locator(".guide-card h2")).toHaveCount(0);
  expect(await page.locator(".guide-card h3").count()).toBeGreaterThan(0);

  await page.goto("/plugins/livecut-redux");
  await expect(page.locator("#related-title")).toHaveText("Related plugins");
  expect(await page.locator(".related__card").count()).toBeGreaterThanOrEqual(
    3
  );
  await expect(page.locator('a[rel="prev"], a[rel="next"]')).toHaveCount(0);

  await page.goto("/plugins/livecut-redux/changelog");
  await expect(
    page.locator('a[href="/support#troubleshooting"]').first()
  ).toBeVisible();
  await expect(page.locator('a[href="/plugins/free"]').first()).toBeVisible();

  await runSequentially(
    [
      "/learn/pole-field",
      "/about",
      "/how-we-build",
      "/plugins/livecut-redux/manual",
    ],
    async (route) => {
      await page.goto(route, { waitUntil: "domcontentloaded" });
      await expect(page.locator('meta[property="og:type"]')).toHaveAttribute(
        "content",
        "article"
      );
    }
  );
});
