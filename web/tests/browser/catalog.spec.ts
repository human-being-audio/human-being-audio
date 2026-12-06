import { expect, test, type Page } from "@playwright/test";
import { PRODUCTS, STUDIO } from "../../lib/catalog.mjs";

async function noSideScroll(page: Page) {
  const viewport = page.viewportSize()!;
  const widths = test.info().project.name === "mobile" ? [320, 390, viewport.width] : [viewport.width];
  for (const width of widths) {
    await page.setViewportSize({ width, height: viewport.height });
    await page.evaluate(() => document.fonts.ready);
    expect(await page.evaluate(() => document.documentElement.scrollWidth), `${page.url()} at ${width}px`).toBe(width);
  }
  await page.setViewportSize(viewport);
}

test("the catalogue shows every plug-in as a card that opens its page, and the install notes", async ({ page, request }) => {
  const errors: string[] = [];
  page.on("pageerror", (e) => errors.push(e.message));
  await page.goto("/");
  // Read as text (by screen readers and search engines), the stacked headline still has its spaces.
  expect(await page.getByRole("heading", { level: 1 }).textContent()).toBe("Open-source plugins by Human Being Audio.");
  expect(new URL((await page.locator('meta[property="og:url"]').getAttribute("content"))!).href).toBe(new URL("/", STUDIO.website).href);
  const studioMark = page.locator(".site-header .wordmark img");
  const tabIcon = await page.locator('link[rel="icon"]').getAttribute("href");
  expect(await studioMark.count()).toBe(1);
  await expect(studioMark).toHaveAttribute("src", tabIcon!);
  await page.getByRole("link", { name: "Browse the plugins" }).click();
  const cards = page.locator(".card[data-plugin]");
  await expect(cards).toHaveCount(PRODUCTS.length);
  for (const [index, { slug, name, tagline }] of PRODUCTS.entries()) {
    await expect(page.locator('meta[name="description"]')).toHaveAttribute("content", new RegExp(name));
    const card = cards.nth(index);
    await expect(card.getByRole("link", { name, exact: true })).toHaveAttribute("href", `/plugins/${slug}`);
    await expect(card).toContainText(tagline);
    const picture = card.locator("img.card__shot");
    await picture.scrollIntoViewIfNeeded();
    await expect.poll(() => picture.evaluate((el) => (el as HTMLImageElement).naturalWidth)).toBeGreaterThan(0);
  }
  await expect(page.locator("body")).not.toContainText(/polyrift|glassline|human being music/i);
  const links = await page.locator("a[href]").evaluateAll((elements) => elements.map((el) => (el as HTMLAnchorElement).href));
  expect(links.filter((url) => /github\.com\/seandearnaley\//.test(url))).toEqual([]);

  // The family filter is radio chips and CSS alone.
  await page.locator(".filter label").filter({ hasText: "MIDI" }).click();
  await expect(cards.filter({ visible: true })).toHaveCount(PRODUCTS.filter((p) => p.family === "midi").length);
  await page.locator(".filter label").filter({ hasText: "All" }).click();
  await expect(cards.filter({ visible: true })).toHaveCount(PRODUCTS.length);

  for (const id of ["macOS", "Windows", "Ubuntu", "Verify a download"]) {
    const detail = page.locator("#install details").filter({ has: page.getByText(id, { exact: true }) });
    await detail.locator("summary").click();
    await expect(detail).toHaveAttribute("open", "");
  }
  await expect(page.locator("#install")).toContainText("~/Library/Audio/Plug-Ins");
  await noSideScroll(page);

  const { releases, unavailable } = await (await request.get("/api/releases")).json();
  for (const slug of unavailable) await expect(page.locator("#" + slug)).toContainText("Status unavailable");
  for (const release of releases) await expect(page.locator("#" + release.product)).toContainText(`v${release.version}`);
  expect(errors).toEqual([]);
});

test("every plug-in page states its facts, offer, files, structured data and install notes", async ({ page, request }) => {
  const errors: string[] = [];
  page.on("pageerror", (e) => errors.push(e.message));
  const response = await request.get("/api/releases");
  expect(response.ok()).toBe(true);
  const { releases, unavailable } = await response.json();
  for (const { slug, name, kind, tagline } of PRODUCTS) {
    await page.goto(`/plugins/${slug}`);
    await expect(page).toHaveTitle(`${name} · ${kind} · Human Being Audio`);
    await expect(page.locator('link[rel="canonical"]')).toHaveAttribute("href", new URL(`/plugins/${slug}`, STUDIO.website).href);
    await expect(page.locator('meta[property="og:url"]')).toHaveAttribute("content", new URL(`/plugins/${slug}`, STUDIO.website).href);
    await expect(page.locator('meta[property="og:image:alt"]')).toHaveAttribute("content", new RegExp(`^${name}, `));
    await expect(page.getByRole("heading", { level: 1 })).toHaveText(name);
    await expect(page.locator(".product-hero")).toContainText(tagline);
    const [app] = JSON.parse((await page.locator('script[type="application/ld+json"]').textContent())!);
    expect(app).toMatchObject({ "@type": "SoftwareApplication", name, url: new URL(`/plugins/${slug}`, STUDIO.website).href });
    await expect(page.getByRole("link", { name: "Source and build instructions" })).toHaveAttribute(
      "href",
      `${STUDIO.repository}/tree/main/products/${slug}`,
    );
    const picture = page.locator("main img.studio-interface").first();
    // The demo's poster or screenshot is the page's largest picture: it must not wait to be scrolled to.
    await expect(picture).toHaveAttribute("loading", "eager");
    await picture.scrollIntoViewIfNeeded();
    await expect.poll(() => picture.evaluate((el) => (el as HTMLImageElement).naturalWidth)).toBeGreaterThan(0);
    await expect(page.locator("#get details")).not.toHaveCount(0);
    await expect(page.locator("#get")).toContainText(`${name} requires macOS 12 or later and contains universal`);

    const offer = page.locator("#offer");
    if (unavailable.includes(slug)) await expect(offer).toContainText("Download status is temporarily unavailable.");
    const release = releases.find((r: { product: string }) => r.product === slug);
    for (const asset of release?.downloads ?? []) {
      const link = offer.locator(`a[data-track="download"][data-os="${asset.os}"]`);
      // A paid release's installers can live only in the store: no url, so no link.
      if (asset.url) await expect(link).toHaveAttribute("href", asset.url);
      else await expect(link).toHaveCount(0);
    }
  }
  await noSideScroll(page);
  expect(errors).toEqual([]);
});

test("a plug-in page's showcase deck decodes, switches tracks and plays only on request", async ({ page }) => {
  await page.goto("/plugins/tract-form");
  const deck = page.locator('figure[data-showcase="tract-form"]');
  await expect(deck.locator(".showcase__track")).toHaveCount(6);
  const example = deck.locator("audio");
  await expect(example).toHaveAttribute("preload", "none");
  expect(await example.evaluate((el: HTMLAudioElement) => el.paused)).toBe(true);
  const duration = await example.evaluate(async (el: HTMLAudioElement) => {
    await el.play();
    el.pause();
    return el.duration;
  });
  expect(duration).toBeGreaterThan(4.5);
  expect(duration).toBeLessThan(15);

  await deck.locator(".showcase__track").nth(1).click();
  await expect(deck.locator(".showcase__title")).toHaveText("Throat Wobble");
  await expect(example).toHaveAttribute("src", "/audio/tract-form/02-throat-wobble.mp3");
  await expect(deck).toHaveAttribute("data-playing", "true");
  const play = deck.locator(".showcase__play");
  await expect(play).not.toHaveAttribute("aria-pressed");
  await play.click();
  await expect(deck).toHaveAttribute("data-playing", "false");

  await page.goto("/plugins/pole-field");
  await expect(page.locator('figure[data-showcase="pole-field"] .showcase__title')).toHaveText("Ocean Halo Long Notes");
});

test("the sculpture responds to keyboard controls and survives client-side navigation", async ({ page }) => {
  await page.goto("/");
  const slider = page.getByRole("slider", { name: "Chaos" });
  await expect(slider).toHaveAttribute("aria-valuetext", "15 percent");
  await slider.focus();
  await slider.press("ArrowRight");
  await expect(slider).toHaveAttribute("aria-valuetext", "16 percent");
  await page.getByRole("button", { name: "Freeze", exact: true }).click();
  await expect(page.getByRole("button", { name: "Freeze", exact: true })).toHaveAttribute("aria-pressed", "true");

  // Home → a plug-in page and back, then /learn and back: the stage stays, the dock remounts.
  const { slug, name } = PRODUCTS[1];
  await page.locator(".card").filter({ hasText: name }).getByRole("link", { name, exact: true }).click();
  await expect(page).toHaveURL(new RegExp(`/plugins/${slug}$`));
  await expect(page.getByRole("heading", { level: 1 })).toHaveText(name);
  await expect(page.locator(`article[data-stage-plugin][data-plugin="${slug}"]`)).toHaveCount(1);
  await page.getByRole("navigation", { name: "Breadcrumb" }).getByRole("link", { name: "Plugins" }).click();
  await expect(page).toHaveURL(/\/#plugins$/);
  // Back on the catalogue, its window names the plug-in on the stage and marks that card, rather than
  // the server-rendered first product.
  await expect(page.locator(".card[data-active]")).toHaveCount(1);
  await expect
    .poll(() =>
      page.evaluate(() => {
        const label = document.querySelector("[data-window-name]")?.textContent;
        return Boolean(label) && label === document.querySelector(".card[data-active] .card__name")?.textContent;
      }),
    )
    .toBe(true);
  await page.locator(".site-header").getByRole("link", { name: "Learn" }).click();
  await expect(page).toHaveURL(/\/learn$/);
  await page.locator(".site-header .wordmark").click();
  await expect(page).toHaveURL(/\/$/);
  await expect(page.locator("[data-backend]")).not.toHaveText("3D: loading…");
  const remountedSlider = page.getByRole("slider", { name: "Chaos" });
  await expect(remountedSlider).toHaveAttribute("aria-valuetext", "15 percent");
  await remountedSlider.focus();
  await remountedSlider.press("ArrowRight");
  await expect(remountedSlider).toHaveAttribute("aria-valuetext", "16 percent");
});

test("the catalogue and plug-in pages work without JavaScript", async ({ browser, baseURL }) => {
  const context = await browser.newContext({ javaScriptEnabled: false });
  const page = await context.newPage();
  const hashLinksResolve = async () => {
    const hashLinks = await page.locator('a[href^="#"]').evaluateAll((links) => links.map((el) => el.getAttribute("href")!));
    for (const id of hashLinks) await expect(page.locator(id)).toHaveCount(1);
  };
  await page.goto(baseURL!);
  const cards = page.locator(".card[data-plugin]");
  await expect(cards).toHaveCount(PRODUCTS.length);
  await expect(page.locator("a.card__link")).toHaveCount(PRODUCTS.length);
  await hashLinksResolve();

  await page.locator("a.card__link").first().click();
  await expect(page).toHaveURL(new RegExp(`/plugins/${PRODUCTS[0].slug}$`));
  await expect(page.locator("audio[controls]")).toHaveCount(1);
  await expect(page.locator("audio[controls]")).toBeVisible();
  await expect(page.getByRole("link", { name: "Source and build instructions" })).toHaveCount(1);
  await hashLinksResolve();
  await context.close();
});
