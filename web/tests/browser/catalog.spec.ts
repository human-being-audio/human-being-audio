import { expect, test } from "@playwright/test";

import manifest from "../../app/audioManifest.json" with { type: "json" };
import {
  isProductSlug,
  PRODUCTS,
  PRODUCTS_BY_SLUG,
  STUDIO,
} from "../../lib/catalog.ts";
import { PRODUCT_MEDIA } from "../../lib/media.ts";
import { productPageTitle, SITE_DESCRIPTION } from "../../lib/metadata.ts";
import type { ProductRelease } from "../../lib/releases.ts";
import {
  FEATURED,
  featuredOn,
  newLaunches,
  STOCKED_SHELVES,
} from "../../lib/storefront.ts";
import { pluginPath } from "../../lib/structured-data.ts";
import { readReleasesForPage } from "../../server/releases.ts";
import { run } from "../../server/runtime.ts";
import {
  allowPerPage,
  noSideScroll,
  onceThePageHasTheRelease,
  requireViewport,
  runSequentially,
  waitForFonts,
} from "./helpers.ts";

// What the pages should show, read from GitHub the way the pages read it.
const readCatalogue = async (): Promise<{
  releases: ProductRelease[];
  unavailable: string[];
  failed: boolean;
}> => {
  const { releases, errors, unavailable } = await run(readReleasesForPage);
  return { failed: unavailable, releases, unavailable: [...errors.keys()] };
};

const readNaturalWidth = (element: SVGElement | HTMLElement): number =>
  element instanceof HTMLImageElement ? element.naturalWidth : 0;

test("the catalogue shows every plug-in as a card that opens its page, and the install notes", async ({
  page,
}) => {
  const errors: string[] = [];
  page.on("pageerror", (error) => {
    errors.push(error.message);
  });
  await page.goto("/");
  // Read as text (by screen readers and search engines), the stacked headline still has its spaces.
  expect(await page.getByRole("heading", { level: 1 }).textContent()).toBe(
    "Creative plugins by Human Being Audio."
  );
  const ogUrl = await page
    .locator('meta[property="og:url"]')
    .getAttribute("content");
  expect(ogUrl).not.toBeNull();
  expect(new URL(ogUrl ?? "").href).toBe(new URL("/", STUDIO.website).href);
  const studioMark = page.locator(".site-header .wordmark img");
  const iconHrefs = await page
    .locator('link[rel="icon"]')
    .evaluateAll((elements) =>
      elements
        .map((el) => el.getAttribute("href"))
        .filter((href): href is string => href !== null)
    );
  expect(iconHrefs.some((href) => href.includes("favicon.ico"))).toBe(true);
  expect(await studioMark.count()).toBe(1);
  const markSrc = await studioMark.getAttribute("src");
  expect(markSrc).not.toBeNull();
  if (markSrc !== null) {
    expect(iconHrefs).toContain(markSrc);
  }
  await page.getByRole("link", { name: "Browse the plugins" }).click();
  const cards = page.locator(".card[data-plugin]");
  await expect(cards).toHaveCount(PRODUCTS.length);

  // The cards stand shelf by shelf, each shelf's newest first.
  expect(
    await cards.evaluateAll((elements) => elements.map((card) => card.id))
  ).toEqual(
    STOCKED_SHELVES.flatMap(({ products }) =>
      products.map((product) => product.slug)
    )
  );
  await expect(page.locator(".shelf__title")).toHaveText(
    STOCKED_SHELVES.map(({ shelf }) => shelf.label)
  );

  await expect(page.locator('meta[name="description"]')).toHaveAttribute(
    "content",
    SITE_DESCRIPTION
  );
  await runSequentially(PRODUCTS, async ({ slug, name, tagline }) => {
    const card = page.locator(`#${slug}`);
    await expect(card.getByRole("link", { exact: true, name })).toHaveAttribute(
      "href",
      pluginPath(slug)
    );
    await expect(card).toContainText(tagline);
    const picture = card.locator("img.card__shot");
    if (PRODUCT_MEDIA[slug]?.video) {
      const src = await picture.getAttribute("src");
      expect(decodeURIComponent(src ?? "")).toContain(
        `/media/${slug}/${slug}-card.webp`
      );
    }
    await expect(card.getByRole("heading", { name, exact: true })).toHaveCount(
      1
    );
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

  // The Show chips are radio chips and CSS alone: a chip leaves its cards and only the shelves
  // that still hold one.
  const shelves = page.locator(".shelf__title");
  await page.locator(".filter label").filter({ hasText: "MIDI" }).click();
  await expect(cards.filter({ visible: true })).toHaveCount(
    PRODUCTS.filter((product) => product.family === "midi").length
  );
  await expect(shelves.filter({ visible: true })).toHaveText(
    STOCKED_SHELVES.filter(({ shelf }) => shelf.family === "midi").map(
      ({ shelf }) => shelf.label
    )
  );
  await page.locator(".filter label").filter({ hasText: "Free" }).click();
  await expect(cards.filter({ visible: true })).toHaveCount(
    PRODUCTS.filter((product) => product.tier === "free").length
  );
  await expect(shelves.filter({ visible: true })).toHaveText(
    STOCKED_SHELVES.filter(({ products }) =>
      products.some((product) => product.tier === "free")
    ).map(({ shelf }) => shelf.label)
  );
  await page.locator(".filter label").filter({ hasText: "All" }).click();
  await expect(cards.filter({ visible: true })).toHaveCount(PRODUCTS.length);
  await expect(shelves.filter({ visible: true })).toHaveCount(
    STOCKED_SHELVES.length
  );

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
  // Tract Form's note on an older copy, while the site lists Tract Form.
  const olderCopy = "~/Library/Audio/Plug-Ins";
  await (isProductSlug("tract-form")
    ? expect(page.locator("#install")).toContainText(olderCopy)
    : expect(page.locator("#install")).not.toContainText(olderCopy));
  await noSideScroll(page);

  await onceThePageHasTheRelease(page, async () => {
    const { releases, unavailable } = await readCatalogue();
    await runSequentially(unavailable, async (slug) => {
      await expect(page.locator(`#${slug}`)).toContainText(
        "Status unavailable"
      );
    });
    await runSequentially(releases, async (release) => {
      await expect(page.locator(`#${release.product}`)).toContainText(
        `v${release.version}`
      );
    });
    // The spotlight lists the launches that are new and the catalogue flags the same cards. The
    // featured plug-in is one of FEATURED and not one the list already shows; with none of them
    // listed beside it, there is no featured card.
    const fresh = newLaunches(releases, new Date()).map(
      (release) => release.product
    );
    const listed = await page
      .locator(".spotlight__row")
      .evaluateAll((rows) => rows.map((row) => row.getAttribute("href")));
    if (fresh.length > 0) {
      expect(listed).toEqual(fresh.map((slug) => pluginPath(slug)));
    }
    expect(
      await page
        .locator(".card:has(.flag)")
        .evaluateAll((flagged) => flagged.map((card) => card.id).toSorted())
    ).toEqual(fresh.toSorted());
    const shown = listed.flatMap((href) => {
      const slug = href?.replace(/^\/plugins\//u, "") ?? "";
      return isProductSlug(slug) ? [slug] : [];
    });
    const spotlit = page.locator(".spotlight__link");
    if (featuredOn(new Date(), shown) === undefined) {
      await expect(spotlit).toHaveCount(0);
      return;
    }
    const featured = await spotlit.getAttribute("href");
    expect(FEATURED.map((slug) => pluginPath(slug))).toContain(featured);
    expect(listed).not.toContain(featured);
  });
  expect(errors).toEqual([]);
});

// What is out of line among the catalogue's cards as they are laid out now: one line per fault.
// Run in the page, so it reads nothing from this file.
const readCardFaults = (cards: (SVGElement | HTMLElement)[]): string[] => {
  const tolerance = 0.5;
  const measured = cards
    .filter(
      (card): card is HTMLElement =>
        card instanceof HTMLElement && card.offsetHeight > 0
    )
    .map((card) => {
      const box = card.getBoundingClientRect();
      const part = (selector: string): DOMRect =>
        (card.querySelector(selector) ?? card).getBoundingClientRect();
      const price = part(".badge");
      const version = part(".card__meta .muted");
      return {
        fromBottom: box.bottom - price.bottom,
        fromLeft: price.left - box.left,
        fromRight: box.right - version.right,
        row: card.offsetTop,
        slug: card.dataset.plugin ?? "",
        tops: {
          kind: part(".card__kind").top - box.top,
          name: part(".card__name").top - box.top,
          price: price.top - box.top,
          tagline: part(".card__tagline").top - box.top,
        },
        versionOffCentre:
          (version.top + version.bottom - price.top - price.bottom) / 2,
      };
    });
  const faults: string[] = [];
  for (const card of measured) {
    const row = measured.filter((other) => other.row === card.row);
    for (const line of ["kind", "name", "tagline", "price"] as const) {
      const highest = Math.min(...row.map((other) => other.tops[line]));
      if (card.tops[line] - highest > tolerance) {
        faults.push(
          `${card.slug}: its ${line} starts ${(card.tops[line] - highest).toFixed(1)}px below its row's`
        );
      }
    }
    if (Math.abs(card.fromBottom - card.fromLeft) > tolerance) {
      faults.push(
        `${card.slug}: its price is ${card.fromLeft.toFixed(1)}px from the left edge and ${card.fromBottom.toFixed(1)}px from the bottom`
      );
    }
    if (Math.abs(card.fromRight - card.fromLeft) > tolerance) {
      faults.push(
        `${card.slug}: its price is ${card.fromLeft.toFixed(1)}px from the left edge and its version ${card.fromRight.toFixed(1)}px from the right`
      );
    }
    if (Math.abs(card.versionOffCentre) > tolerance) {
      faults.push(
        `${card.slug}: its version sits ${card.versionOffCentre.toFixed(1)}px off its price's centre line`
      );
    }
  }
  return faults;
};

test("a row of catalogue cards keeps each line level, with the price and version on the bottom edge", async ({
  page,
}) => {
  await page.goto("/#plugins");
  await waitForFonts(page);
  const cards = page.locator(".card[data-plugin]");
  const viewport = requireViewport(page);
  // Desktop shows two cards across beside the stage and three below 72rem; a phone shows one.
  const widths =
    test.info().project.name === "mobile"
      ? [viewport.width]
      : [viewport.width, 1024];
  await runSequentially(widths, async (width) => {
    await page.setViewportSize({ height: viewport.height, width });
    await runSequentially(["All", "Effects", "Free"], async (family) => {
      await page.locator(".filter label").filter({ hasText: family }).click();
      expect(
        await cards.evaluateAll(readCardFaults),
        `${family} at ${width}px. A card's picture, kind, name, tagline and price line take the catalogue list's own rows (.card and .card__body: grid-template-rows: subgrid in app/globals.css), so anything added to a card needs a row of its own and the spans raised to match.`
      ).toEqual([]);
    });
  });
});

test("every plug-in page states its facts, offer, files, structured data and install notes", async ({
  page,
}) => {
  allowPerPage(PRODUCTS.length);
  const errors: string[] = [];
  page.on("pageerror", (error) => {
    errors.push(error.message);
  });
  let catalogue = await readCatalogue();
  expect(catalogue.failed, "GitHub's release list could not be read").toBe(
    false
  );

  await runSequentially(
    PRODUCTS,
    async ({ slug, name, kind, tagline, tier }) => {
      const path = pluginPath(slug);
      await page.goto(path);
      await expect(page).toHaveTitle(
        `${productPageTitle({ kind, name, slug, tier })} · Human Being Audio`
      );
      await expect(page.locator('link[rel="canonical"]')).toHaveAttribute(
        "href",
        new URL(path, STUDIO.website).href
      );
      await expect(page.locator('meta[property="og:url"]')).toHaveAttribute(
        "content",
        new URL(path, STUDIO.website).href
      );
      await expect(
        page.locator('meta[property="og:image:alt"]')
      ).toHaveAttribute("content", new RegExp(`^${name}, `, "u"));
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
        url: new URL(path, STUDIO.website).href,
      });
      await expect(
        page.getByRole("link", { name: "Source and build instructions" })
      ).toHaveAttribute(
        "href",
        `${STUDIO.repository}/tree/main/products/${slug}`
      );
      const picture = page.locator("main img.studio-interface").first();
      const video = PRODUCT_MEDIA[slug]?.video;
      if (video) {
        expect(
          decodeURIComponent((await picture.getAttribute("src")) ?? "")
        ).toContain(video.poster);
      }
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
      await onceThePageHasTheRelease(page, async (again) => {
        if (again) {
          catalogue = await readCatalogue();
        }
        if (catalogue.unavailable.includes(slug)) {
          await expect(offer).toContainText(
            "Download status is temporarily unavailable."
          );
        }
        const release = catalogue.releases.find(
          (entry) => entry.product === slug
        );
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
    }
  );

  await noSideScroll(page);
  expect(errors).toEqual([]);
});

// A free plug-in's page, listed whichever way lib/listing.ts is set.
const SHOWCASE = "kick-stencil";

test("a failed preview offers a retry and clears the message on playback or a track change", async ({
  page,
}) => {
  const [first] = manifest[SHOWCASE];
  const clip = `**${first.src}`;
  await page.route(clip, async (route) => {
    await route.abort();
  });
  await page.goto(pluginPath(SHOWCASE));
  const deck = page.locator(`figure[data-showcase="${SHOWCASE}"]`);
  const play = deck.locator(".showcase__play");
  const problem = deck.getByRole("status");
  await play.click();
  await expect(problem).toContainText("Press Play to retry");
  await expect(deck).toHaveAttribute("data-playing", "false");
  await page.unroute(clip);
  await play.click();
  await expect(deck).toHaveAttribute("data-playing", "true");
  await expect(problem).toBeEmpty();
  await play.click();
  await page.route(clip, async (route) => {
    await route.abort();
  });
  const tracks = deck.locator(".showcase__track");
  await tracks.nth(1).click();
  await tracks.first().click();
  await expect(problem).toContainText("Press Play to retry");
  await tracks.nth(1).click();
  await expect(problem).toBeEmpty();
  await expect(deck).toHaveAttribute("data-playing", "true");
});

test("a plug-in page's showcase deck decodes, switches tracks and plays only on request", async ({
  page,
}) => {
  const [, second] = manifest[SHOWCASE];
  await page.goto(pluginPath(SHOWCASE));
  const deck = page.locator(`figure[data-showcase="${SHOWCASE}"]`);
  await expect(deck.locator(".showcase__track")).toHaveCount(
    manifest[SHOWCASE].length
  );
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
  await expect(deck.locator(".showcase__title:visible")).toHaveText(
    second?.title ?? ""
  );
  await expect(example).toHaveAttribute("src", second?.src ?? "");
  await expect(deck).toHaveAttribute("data-playing", "true");
  const play = deck.locator(".showcase__play");
  await expect(play).not.toHaveAttribute("aria-pressed");
  await play.click();
  await expect(deck).toHaveAttribute("data-playing", "false");

  await page.goto("/plugins/pole-field");
  await expect(
    page.locator('figure[data-showcase="pole-field"] .showcase__title:visible')
  ).toHaveText("Ocean Halo Long Notes");
});

test("changing clips and Auto keeps the player controls and Inside in place", async ({
  page,
  isMobile,
}) => {
  await page.goto(pluginPath(SHOWCASE));
  const deck = page.locator('.showcase[data-ready="true"]');
  const next = deck.getByRole("button", {
    name: `Next ${PRODUCTS_BY_SLUG[SHOWCASE].name} clip`,
  });
  const auto = deck.getByRole("button", { name: "Auto-advance clips" });
  const layout = async () =>
    await page
      .locator(
        ".showcase, .showcase__play, .showcase__transport, .showcase__stage, .showcase__tracks, #inside-title"
      )
      .evaluateAll((elements) =>
        elements.map((element) => {
          const { height, left, top, width } = element.getBoundingClientRect();
          return { height, left, top: top + window.scrollY, width };
        })
      );

  const widths = isMobile ? [320, 390, 1024] : [575, 576, 1280, 1440];
  await runSequentially(widths, async (width) => {
    await page.setViewportSize({ height: 900, width });
    await next.scrollIntoViewIfNeeded();
    await expect(next).toBeInViewport();
    await waitForFonts(page);
    const before = await layout();
    await runSequentially(manifest[SHOWCASE], async ({ title, tag, note }) => {
      await expect(deck.locator(".showcase__title:visible")).toHaveText(title);
      await expect(deck.locator(".showcase__badge:visible")).toHaveText(tag);
      await expect(deck.locator(".showcase__note")).toHaveText(note, {
        useInnerText: true,
      });
      expect(await layout(), `${title} at ${width}px`).toEqual(before);
      await next.click();
    });
    await auto.click();
    expect(await layout(), `Auto off at ${width}px`).toEqual(before);
    await auto.click();
  });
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
  // The reel's second sculpture: Tract Form, or Pole Field while the site doesn't list it.
  const reeled =
    PRODUCTS_BY_SLUG[isProductSlug("tract-form") ? "tract-form" : "pole-field"];
  await expect(page.locator("[data-hero-name]")).toHaveText("Livecut Redux");
  await page.getByRole("button", { name: "Next sculpture" }).click();
  await expect(page.locator("[data-hero-name]")).toHaveText(reeled.name);
  await expect(page.locator("[data-hero-link]")).toHaveAttribute(
    "href",
    pluginPath(reeled.slug)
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
  await expect(page).toHaveURL(new RegExp(`${pluginPath(reeled.slug)}$`, "u"));
  await expect(page.getByRole("heading", { level: 1 })).toHaveText(reeled.name);
  await page
    .getByRole("navigation", { name: "Breadcrumb" })
    .getByRole("link", { name: "Plugins" })
    .click();
  await expect(page).toHaveURL(/\/plugins$/u);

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
  await expect(page).toHaveURL(new RegExp(`${pluginPath(slug)}$`, "u"));
  await expect(page.getByRole("heading", { level: 1 })).toHaveText(name);
  await expect(
    page.locator(`article[data-stage-plugin][data-plugin="${slug}"]`)
  ).toHaveCount(1);
  await page
    .getByRole("navigation", { name: "Breadcrumb" })
    .getByRole("link", { name: "Plugins" })
    .click();
  await expect(page).toHaveURL(/\/plugins$/u);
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

  await page.locator(`#${firstProduct.slug} a.card__link`).click();
  await expect(page).toHaveURL(
    new RegExp(`${pluginPath(firstProduct.slug)}$`, "u")
  );
  await expect(page.locator("audio[controls]")).toHaveCount(1);
  await expect(page.locator("audio[controls]")).toBeVisible();
  await expect(
    page.getByRole("link", { name: "Source and build instructions" })
  ).toHaveCount(1);
  await hashLinksResolve();
  await context.close();
});
