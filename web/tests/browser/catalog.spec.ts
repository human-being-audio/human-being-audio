import { expect, test } from "@playwright/test";

import { PRODUCTS, STUDIO } from "../../lib/catalog.ts";
import { isRecord, noSideScroll, runSequentially } from "./helpers.ts";

interface ApiReleaseDownload {
  os: string;
  url?: string;
}

interface ApiReleaseEntry {
  product: string;
  version: string;
  downloads: ApiReleaseDownload[];
}

interface ReleasesResponsePayload {
  releases: ApiReleaseEntry[];
  unavailable: string[];
}

const parseReleasesPayload = (payload: unknown): ReleasesResponsePayload => {
  if (!isRecord(payload)) {
    return { releases: [], unavailable: [] };
  }
  const unavailable = Array.isArray(payload.unavailable)
    ? payload.unavailable.filter(
        (item): item is string => typeof item === "string"
      )
    : [];
  const releases: ApiReleaseEntry[] = [];
  if (Array.isArray(payload.releases)) {
    for (const item of payload.releases) {
      if (
        isRecord(item) &&
        typeof item.product === "string" &&
        typeof item.version === "string" &&
        Array.isArray(item.downloads)
      ) {
        const downloads: ApiReleaseDownload[] = [];
        for (const asset of item.downloads) {
          if (isRecord(asset) && typeof asset.os === "string") {
            downloads.push({
              os: asset.os,
              ...(typeof asset.url === "string" ? { url: asset.url } : {}),
            });
          }
        }
        releases.push({
          downloads,
          product: item.product,
          version: item.version,
        });
      }
    }
  }
  return { releases, unavailable };
};

const readNaturalWidth = (element: SVGElement | HTMLElement): number =>
  element instanceof HTMLImageElement ? element.naturalWidth : 0;

test("the catalogue shows every plug-in as a card that opens its page, and the install notes", async ({
  page,
  request,
}) => {
  const errors: string[] = [];
  page.on("pageerror", (error) => {
    errors.push(error.message);
  });
  await page.goto("/");
  // Read as text (by screen readers and search engines), the stacked headline still has its spaces.
  expect(await page.getByRole("heading", { level: 1 }).textContent()).toBe(
    "Open-source plugins by Human Being Audio."
  );
  const ogUrl = await page
    .locator('meta[property="og:url"]')
    .getAttribute("content");
  expect(ogUrl).not.toBeNull();
  expect(new URL(ogUrl ?? "").href).toBe(new URL("/", STUDIO.website).href);
  const studioMark = page.locator(".site-header .wordmark img");
  const tabIcon = await page.locator('link[rel="icon"]').getAttribute("href");
  expect(tabIcon).not.toBeNull();
  expect(await studioMark.count()).toBe(1);
  if (tabIcon !== null) {
    await expect(studioMark).toHaveAttribute("src", tabIcon);
  }
  await page.getByRole("link", { name: "Browse the plugins" }).click();
  const cards = page.locator(".card[data-plugin]");
  await expect(cards).toHaveCount(PRODUCTS.length);

  await runSequentially(PRODUCTS, async ({ slug, name, tagline }, index) => {
    await expect(page.locator('meta[name="description"]')).toHaveAttribute(
      "content",
      new RegExp(name, "u")
    );
    const card = cards.nth(index);
    await expect(card.getByRole("link", { exact: true, name })).toHaveAttribute(
      "href",
      `/plugins/${slug}`
    );
    await expect(card).toContainText(tagline);
    const picture = card.locator("img.card__shot");
    await picture.scrollIntoViewIfNeeded();
    await expect
      .poll(async () => await picture.evaluate(readNaturalWidth))
      .toBeGreaterThan(0);
  });

  await expect(page.locator("body")).not.toContainText(
    /polyrift|glassline|human being music/iu
  );
  const links = await page
    .locator("a[href]")
    .evaluateAll((elements) =>
      elements
        .filter(
          (element): element is HTMLAnchorElement =>
            element instanceof HTMLAnchorElement
        )
        .map((element) => element.href)
    );
  expect(
    links.filter((url) => /github\.com\/seandearnaley\//u.test(url))
  ).toEqual([]);

  // The family filter is radio chips and CSS alone.
  await page.locator(".filter label").filter({ hasText: "MIDI" }).click();
  await expect(cards.filter({ visible: true })).toHaveCount(
    PRODUCTS.filter((product) => product.family === "midi").length
  );
  await page.locator(".filter label").filter({ hasText: "All" }).click();
  await expect(cards.filter({ visible: true })).toHaveCount(PRODUCTS.length);

  await runSequentially(
    ["macOS", "Windows", "Ubuntu", "Verify a download"],
    async (id) => {
      const detail = page
        .locator("#install details")
        .filter({ has: page.getByText(id, { exact: true }) });
      await detail.locator("summary").click();
      await expect(detail).toHaveAttribute("open", "");
    }
  );
  await expect(page.locator("#install")).toContainText(
    "~/Library/Audio/Plug-Ins"
  );
  await noSideScroll(page);

  const releasesResponse = await request.get("/api/releases");
  const { releases, unavailable } = parseReleasesPayload(
    await releasesResponse.json()
  );
  await runSequentially(unavailable, async (slug) => {
    await expect(page.locator(`#${slug}`)).toContainText("Status unavailable");
  });
  await runSequentially(releases, async (release) => {
    await expect(page.locator(`#${release.product}`)).toContainText(
      `v${release.version}`
    );
  });
  expect(errors).toEqual([]);
});

test("every plug-in page states its facts, offer, files, structured data and install notes", async ({
  page,
  request,
}) => {
  const errors: string[] = [];
  page.on("pageerror", (error) => {
    errors.push(error.message);
  });
  const response = await request.get("/api/releases");
  expect(response.ok()).toBe(true);
  const { releases, unavailable } = parseReleasesPayload(await response.json());

  await runSequentially(PRODUCTS, async ({ slug, name, kind, tagline }) => {
    await page.goto(`/plugins/${slug}`);
    await expect(page).toHaveTitle(`${name} · ${kind} · Human Being Audio`);
    await expect(page.locator('link[rel="canonical"]')).toHaveAttribute(
      "href",
      new URL(`/plugins/${slug}`, STUDIO.website).href
    );
    await expect(page.locator('meta[property="og:url"]')).toHaveAttribute(
      "content",
      new URL(`/plugins/${slug}`, STUDIO.website).href
    );
    await expect(page.locator('meta[property="og:image:alt"]')).toHaveAttribute(
      "content",
      new RegExp(`^${name}, `, "u")
    );
    await expect(page.getByRole("heading", { level: 1 })).toHaveText(name);
    await expect(page.locator(".product-hero")).toContainText(tagline);
    const jsonLdText = await page
      .locator('script[type="application/ld+json"]')
      .textContent();
    expect(jsonLdText).not.toBeNull();
    const parsedJsonLd: unknown = JSON.parse(jsonLdText ?? "[]");
    const app: unknown = Array.isArray(parsedJsonLd)
      ? parsedJsonLd[0]
      : undefined;
    expect(app).toMatchObject({
      "@type": "SoftwareApplication",
      name,
      url: new URL(`/plugins/${slug}`, STUDIO.website).href,
    });
    await expect(
      page.getByRole("link", { name: "Source and build instructions" })
    ).toHaveAttribute(
      "href",
      `${STUDIO.repository}/tree/main/products/${slug}`
    );
    const picture = page.locator("main img.studio-interface").first();
    // The demo's poster or screenshot is the page's largest picture: it must not wait to be scrolled to.
    await expect(picture).toHaveAttribute("loading", "eager");
    await picture.scrollIntoViewIfNeeded();
    await expect
      .poll(async () => await picture.evaluate(readNaturalWidth))
      .toBeGreaterThan(0);
    await expect(page.locator("#get details")).not.toHaveCount(0);
    await expect(page.locator("#get")).toContainText(
      `${name} requires macOS 12 or later and contains universal`
    );

    const offer = page.locator("#offer");
    if (unavailable.includes(slug)) {
      await expect(offer).toContainText(
        "Download status is temporarily unavailable."
      );
    }
    const release = releases.find((entry) => entry.product === slug);
    await runSequentially(release?.downloads ?? [], async (asset) => {
      const link = offer.locator(
        `a[data-track="download"][data-os="${asset.os}"]`
      );
      // A paid release's installers can live only in the store: no url, so no link.
      await (asset.url !== undefined && asset.url.length > 0
        ? expect(link).toHaveAttribute("href", asset.url)
        : expect(link).toHaveCount(0));
    });
  });

  await noSideScroll(page);
  expect(errors).toEqual([]);
});

test("a plug-in page's showcase deck decodes, switches tracks and plays only on request", async ({
  page,
}) => {
  await page.goto("/plugins/tract-form");
  const deck = page.locator('figure[data-showcase="tract-form"]');
  await expect(deck.locator(".showcase__track")).toHaveCount(6);
  const example = deck.locator("audio");
  await expect(example).toHaveAttribute("preload", "none");
  expect(
    await example.evaluate((element: HTMLAudioElement) => element.paused)
  ).toBe(true);
  const duration = await example.evaluate(async (element: HTMLAudioElement) => {
    await element.play();
    element.pause();
    return element.duration;
  });
  expect(duration).toBeGreaterThan(4.5);
  expect(duration).toBeLessThan(15);

  await deck.locator(".showcase__track").nth(1).click();
  await expect(deck.locator(".showcase__title")).toHaveText("Throat Wobble");
  await expect(example).toHaveAttribute(
    "src",
    "/audio/tract-form/02-throat-wobble.mp3"
  );
  await expect(deck).toHaveAttribute("data-playing", "true");
  const play = deck.locator(".showcase__play");
  await expect(play).not.toHaveAttribute("aria-pressed");
  await play.click();
  await expect(deck).toHaveAttribute("data-playing", "false");

  await page.goto("/plugins/pole-field");
  await expect(
    page.locator('figure[data-showcase="pole-field"] .showcase__title')
  ).toHaveText("Ocean Halo Long Notes");
});

test("the sculpture expander, vowel pad and keyboard controls work cleanly across navigation", async ({
  page,
}) => {
  await page.goto("/");

  // Wait for the client-side sculpture controller to hydrate and bind.
  await expect(page.locator("[data-backend]")).not.toHaveText("3D: loading…");

  // Controls are folded away by default behind the top-right expander in the hero stage.
  const toggle = page.locator("[data-dock-toggle]");
  const dockShell = page.locator("#sculpture-dock");
  await expect(toggle).toHaveAccessibleName("Play with sculpture");
  await expect(toggle).toHaveAttribute("aria-expanded", "false");
  await expect(dockShell).toHaveAttribute("data-open", "false");
  await expect(dockShell).toBeHidden();
  await noSideScroll(page);

  // The bottom-right caption steps through sculptures without triggering a page reload.
  await expect(page.locator("[data-hero-name]")).toHaveText("Livecut Redux");
  await page.getByRole("button", { name: "Next sculpture" }).click();
  await expect(page.locator("[data-hero-name]")).toHaveText("Tract Form");
  await expect(page.locator("[data-hero-link]")).toHaveAttribute(
    "href",
    "/plugins/tract-form"
  );

  // Opening the expander reveals the console cleanly.
  await toggle.click();
  await expect(toggle).toHaveAccessibleName("Hide controls");
  await expect(toggle).toHaveAttribute("aria-expanded", "true");
  await expect(dockShell).toHaveAttribute("data-open", "true");
  await expect(dockShell).toBeVisible();
  await noSideScroll(page);

  // Wait for the dock's expand animation to settle, then verify XY pad drag has zero selection
  // and zero headline layout shift — even when dragging past the pad edges.
  const pad = page.locator("[data-vowel-pad]");
  await pad.scrollIntoViewIfNeeded();
  await expect
    .poll(async () => {
      const rect = await pad.boundingBox();
      return rect !== null && rect.height > 80 && rect.width > 120;
    })
    .toBe(true);
  await page.evaluate(
    async () =>
      await Promise.all(
        document
          .querySelector("#sculpture-dock")
          ?.getAnimations()
          .map(async (animation) => await animation.finished) ?? []
      )
  );
  await pad.scrollIntoViewIfNeeded();
  const box = await pad.boundingBox();
  expect(box).not.toBeNull();
  const h1 = page.getByRole("heading", { level: 1 });
  const beforeTitleRect = await h1.evaluate((el) => {
    const { top, bottom, height, width } = el.getBoundingClientRect();
    return { bottom, height, top, width };
  });
  const beforeHz = await page.locator('[data-readout="hz"]').textContent();
  if (box !== null) {
    await page.mouse.move(box.x + box.width * 0.14, box.y + box.height * 0.16);
    await page.mouse.down();
    await page.mouse.move(box.x + box.width * 1.1, box.y + box.height * 1.15, {
      steps: 12,
    });
    await page.mouse.move(box.x + box.width * 0.22, box.y + box.height * 0.72, {
      steps: 8,
    });
    await page.mouse.up();
  }
  const selectedText = await page.evaluate(
    () => globalThis.getSelection()?.toString() ?? ""
  );
  expect(selectedText).toBe("");
  const afterTitleRect = await h1.evaluate((el) => {
    const { top, bottom, height, width } = el.getBoundingClientRect();
    return { bottom, height, top, width };
  });
  expect(afterTitleRect).toEqual(beforeTitleRect);
  await expect(page.locator('[data-readout="hz"]')).not.toHaveText(
    beforeHz ?? ""
  );

  const slider = page.getByRole("slider", { name: "Chaos" });
  await expect(slider).toHaveAttribute("aria-valuetext", "15 percent");
  await slider.focus();
  await slider.press("ArrowRight");
  await expect(slider).toHaveAttribute("aria-valuetext", "16 percent");

  await page.getByRole("button", { exact: true, name: "Freeze" }).click();
  await expect(
    page.getByRole("button", { exact: true, name: "Freeze" })
  ).toHaveAttribute("aria-pressed", "true");

  // Closing collapses the console and returns focus to the expander button.
  await page.getByRole("button", { name: "Close sculpture controls" }).click();
  await expect(toggle).toHaveAttribute("aria-expanded", "false");
  await expect(dockShell).toHaveAttribute("data-open", "false");
  await expect(toggle).toBeFocused();

  // Clicking the hero caption link after advancing the reel navigates to that displayed plugin
  // (verifying React Link state updated, not just the DOM href attribute).
  await page.locator("[data-hero-link]").click();
  await expect(page).toHaveURL(/\/plugins\/tract-form$/u);
  await expect(page.getByRole("heading", { level: 1 })).toHaveText(
    "Tract Form"
  );
  await page
    .getByRole("navigation", { name: "Breadcrumb" })
    .getByRole("link", { name: "Plugins" })
    .click();
  await expect(page).toHaveURL(/\/#plugins$/u);

  // Home → a plug-in page and back, then /learn and back: the stage stays, the dock remounts.
  const [, secondProduct] = PRODUCTS;
  if (secondProduct === undefined) {
    throw new Error("Expected at least two products in catalog");
  }
  const { slug, name } = secondProduct;
  await page
    .locator(".card")
    .filter({ hasText: name })
    .getByRole("link", { exact: true, name })
    .click();
  await expect(page).toHaveURL(new RegExp(`/plugins/${slug}$`, "u"));
  await expect(page.getByRole("heading", { level: 1 })).toHaveText(name);
  await expect(
    page.locator(`article[data-stage-plugin][data-plugin="${slug}"]`)
  ).toHaveCount(1);
  await page
    .getByRole("navigation", { name: "Breadcrumb" })
    .getByRole("link", { name: "Plugins" })
    .click();
  await expect(page).toHaveURL(/\/#plugins$/u);
  // Back on the catalogue, its window names the plug-in on the stage and marks that card, rather than
  // the server-rendered first product.
  await expect(page.locator(".card[data-active]")).toHaveCount(1);
  await expect
    .poll(
      async () =>
        await page.evaluate(() => {
          const label =
            document.querySelector("[data-window-name]")?.textContent;
          return (
            typeof label === "string" &&
            label.length > 0 &&
            label ===
              document.querySelector(".card[data-active] .card__name")
                ?.textContent
          );
        })
    )
    .toBe(true);
  await page
    .locator(".site-header")
    .getByRole("link", { name: "Learn" })
    .click();
  await expect(page).toHaveURL(/\/learn$/u);
  await page.locator(".site-header .wordmark").click();
  await expect(page).toHaveURL(/\/$/u);
  const remountedToggle = page.getByRole("button", {
    name: "Play with sculpture",
  });
  await expect(remountedToggle).toHaveAttribute("aria-expanded", "false");
  await remountedToggle.click();
  await expect(page.locator("[data-backend]")).not.toHaveText("3D: loading…");
  const remountedSlider = page.getByRole("slider", { name: "Chaos" });
  await expect(remountedSlider).toHaveAttribute("aria-valuetext", "15 percent");
  await remountedSlider.focus();
  await remountedSlider.press("ArrowRight");
  await expect(remountedSlider).toHaveAttribute("aria-valuetext", "16 percent");
});

test("the catalogue and plug-in pages work without JavaScript", async ({
  browser,
  baseURL,
}) => {
  const [firstProduct] = PRODUCTS;
  if (firstProduct === undefined) {
    throw new Error("Expected at least one product in catalog");
  }
  const context = await browser.newContext({ javaScriptEnabled: false });
  const page = await context.newPage();
  const hashLinksResolve = async (): Promise<void> => {
    const hashLinks = await page
      .locator('a[href^="#"]')
      .evaluateAll((links) =>
        links
          .map((element) => element.getAttribute("href"))
          .filter((href): href is string => typeof href === "string")
      );
    await runSequentially(hashLinks, async (id) => {
      await expect(page.locator(id)).toHaveCount(1);
    });
  };
  await page.goto(baseURL ?? "http://127.0.0.1:4371");
  const cards = page.locator(".card[data-plugin]");
  await expect(cards).toHaveCount(PRODUCTS.length);
  await expect(page.locator("a.card__link")).toHaveCount(PRODUCTS.length);
  await hashLinksResolve();

  await page.locator("a.card__link").first().click();
  await expect(page).toHaveURL(
    new RegExp(`/plugins/${firstProduct.slug}$`, "u")
  );
  await expect(page.locator("audio[controls]")).toHaveCount(1);
  await expect(page.locator("audio[controls]")).toBeVisible();
  await expect(
    page.getByRole("link", { name: "Source and build instructions" })
  ).toHaveCount(1);
  await hashLinksResolve();
  await context.close();
});
