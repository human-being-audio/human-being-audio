import { expect, test } from "@playwright/test";

import { isProductSlug, PRODUCTS_BY_SLUG } from "../../lib/catalog.ts";
import { PRODUCT_MEDIA } from "../../lib/media.ts";
import { pluginPath } from "../../lib/structured-data.ts";
import { allowPerPage, runSequentially } from "./helpers.ts";

const readNaturalWidth = (element: SVGElement | HTMLElement): number =>
  element instanceof HTMLImageElement ? element.naturalWidth : 0;

test("the Livecut Redux demo loads only on request, takes turns with the audio deck, and the gallery opens full-size shots", async ({
  page,
}) => {
  const errors: string[] = [];
  page.on("pageerror", (error) => {
    errors.push(error.message);
  });
  const videoRequests: string[] = [];
  page.on("request", (req) => {
    if (/\.(?:mp4|webm|vtt)(?:\?|$)/u.test(req.url())) {
      videoRequests.push(req.url());
    }
  });

  await page.goto("/plugins/livecut-redux");
  const card = page.locator('article[data-plugin="livecut-redux"]');
  const play = card.getByRole("link", {
    name: "Play the 1:29 Livecut Redux demo video, with sound",
  });
  await play.scrollIntoViewIfNeeded();
  await expect(play).toHaveAttribute(
    "href",
    "/media/livecut-redux/livecut-redux-demo.mp4"
  );
  const poster = card.locator("img.studio-interface");
  await expect
    .poll(async () => await poster.evaluate(readNaturalWidth))
    .toBeGreaterThan(0);
  await expect(card.locator("video")).toHaveCount(0);
  expect(videoRequests).toEqual([]);

  const deck = page.locator('figure[data-showcase="livecut-redux"]');
  await deck.locator(".showcase__play").click();
  await expect(deck).toHaveAttribute("data-playing", "true");

  await play.click();
  const video = card.locator("video");
  await expect(video).toBeVisible();
  await expect
    .poll(
      async () =>
        await video.evaluate((element: HTMLVideoElement) => element.currentTime)
    )
    .toBeGreaterThan(0.3);
  expect(
    await video.evaluate(
      (element: HTMLVideoElement) =>
        !element.paused &&
        !element.muted &&
        Math.abs(element.duration - 89.3) < 0.1
    )
  ).toBe(true);
  const captions = video.locator(
    'track[kind="captions"][srclang="en"][label="English"]'
  );
  await expect(captions).toHaveAttribute(
    "src",
    "/media/livecut-redux/livecut-redux-demo.vtt"
  );
  await captions.evaluate((element: HTMLTrackElement) => {
    element.track.mode = "showing";
  });
  await expect
    .poll(
      async () =>
        await captions.evaluate(
          (element: HTMLTrackElement) =>
            element.readyState === HTMLTrackElement.LOADED
        )
    )
    .toBe(true);
  const cues = await captions.evaluate((element: HTMLTrackElement) =>
    [...(element.track.cues ?? [])]
      .filter((cue) => cue instanceof VTTCue)
      .map((cue) => cue.text)
  );
  expect(cues).toContain(
    "Listen to the snare as I slide across these two pads."
  );
  expect(cues).toContain(
    "That's Livecut Redux. It's free from Human Being Audio."
  );
  await expect(deck).toHaveAttribute("data-playing", "false");
  // Media keys and the lock screen now drive the video, not the deck that played before it.
  expect(
    await page.evaluate(() => navigator.mediaSession.metadata?.title)
  ).toBe("Livecut Redux · Product Sessions");

  await deck.locator(".showcase__play").click();
  await expect
    .poll(
      async () =>
        await video.evaluate((element: HTMLVideoElement) => element.paused)
    )
    .toBe(true);

  const thumbs = card
    .getByRole("list", { name: "Livecut Redux screenshots" })
    .getByRole("link");
  const shots = PRODUCT_MEDIA["livecut-redux"]?.gallery ?? [];
  expect(shots).toHaveLength(8);
  await expect(thumbs).toHaveCount(8);
  await thumbs.nth(1).click();
  const dialog = page.getByRole("dialog", {
    name: "Livecut Redux screenshots",
  });
  await expect(dialog).toBeVisible();
  await expect(dialog).toContainText(`2 / 8 · ${shots[1]?.label}`);
  await expect(dialog.getByRole("figure")).toBeFocused();
  await expect(dialog.locator("figcaption")).toHaveAttribute(
    "aria-live",
    "polite"
  );
  await dialog.locator("figcaption").click();
  await expect(dialog).toBeVisible();
  const shot = dialog.getByRole("img");
  // naturalWidth is density-corrected, so check the width of the file the browser chose instead.
  const chosenWidth = async (): Promise<number> =>
    await shot.evaluate((element) => {
      if (!(element instanceof HTMLImageElement)) {
        return 0;
      }
      return element.complete && element.naturalWidth > 0
        ? Number(new URL(element.currentSrc).searchParams.get("w"))
        : 0;
    });
  await expect.poll(chosenWidth).toBeGreaterThanOrEqual(1000);
  await page.keyboard.press("ArrowRight");
  await expect(dialog).toContainText(`3 / 8 · ${shots[2]?.label}`);
  await page.keyboard.press("Escape");
  await expect(dialog).toBeHidden();
  await thumbs.first().click();
  await expect(dialog).toBeVisible();
  // Click the backdrop to close the modal.
  await page.mouse.click(4, 4);
  await expect(dialog).toBeHidden();
  expect(errors).toEqual([]);
});

test("without JavaScript the demo and screenshots are plain links to the files", async ({
  browser,
  baseURL,
}) => {
  const context = await browser.newContext({ javaScriptEnabled: false });
  const page = await context.newPage();
  await page.goto(new URL("/plugins/livecut-redux", baseURL).href);
  const card = page.locator('article[data-plugin="livecut-redux"]');
  await expect(card.getByRole("link", { name: /demo video/u })).toHaveAttribute(
    "href",
    "/media/livecut-redux/livecut-redux-demo.mp4"
  );
  const first = card
    .getByRole("list", { name: "Livecut Redux screenshots" })
    .getByRole("link")
    .first();
  const firstShot = PRODUCT_MEDIA["livecut-redux"]?.gallery?.[0]?.src;
  expect(firstShot).toMatch(/^\/media\/livecut-redux\/gallery\/.+\.webp$/u);
  await expect(first).toHaveAttribute("href", firstShot ?? "");
  const files = [
    "/media/livecut-redux/livecut-redux-demo.mp4",
    firstShot ?? "",
  ];
  const responses = await Promise.all(
    files.map(async (file) => await page.request.get(file))
  );
  expect(responses.map((response) => response.ok())).toEqual([true, true]);
  await context.close();
});

test("every product with media shows its demo link and screenshot thumbnails", async ({
  page,
}) => {
  const entries = Object.entries(PRODUCT_MEDIA);
  allowPerPage(entries.length);
  await runSequentially(entries, async ([slug, media]) => {
    if (!isProductSlug(slug) || media === undefined) {
      return;
    }
    await page.goto(pluginPath(slug));
    const card = page.locator(`article[data-plugin="${slug}"]`);
    const { name } = PRODUCTS_BY_SLUG[slug];
    if (media.video !== undefined) {
      await expect(card.locator(".product-video__poster img")).toHaveAttribute(
        "alt",
        media.video.posterAlt
      );
      await expect(card.locator(".product-video__caption")).toHaveText(
        media.video.caption
      );
      const mp4 = media.video.sources.find((source) =>
        source.src.endsWith(".mp4")
      )?.src;
      expect(mp4).toBeDefined();
      if (mp4 !== undefined) {
        await expect(
          card.getByRole("link", {
            name: new RegExp(`${name} demo video`, "u"),
          })
        ).toHaveAttribute("href", mp4);
      }
    }
    const thumbs = card
      .getByRole("list", { name: `${name} screenshots` })
      .getByRole("link");
    await expect(thumbs).toHaveCount(media.gallery?.length ?? 0);
    const poster = card.locator("img.studio-interface");
    await poster.scrollIntoViewIfNeeded();
    await expect
      .poll(async () => await poster.evaluate(readNaturalWidth))
      .toBeGreaterThan(0);
  });
});

test("the free Afterbar page explains experiments and OpenAI usage before playback", async ({
  page,
}) => {
  await page.goto("/plugins/afterbar");
  const main = page.locator("main");
  await expect(main).toContainText("Features and presets may change");
  await expect(main).toContainText("no guarantee");
  const afterbar = main;
  await expect(afterbar).toContainText("pay for API usage");
  await afterbar
    .getByRole("link", { name: /Play the .* Afterbar demo video/u })
    .click();
  const video = afterbar.locator("video");
  await expect(video.locator('track[kind="captions"]')).toHaveAttribute(
    "src",
    "/media/afterbar/afterbar-demo.vtt"
  );
  await expect
    .poll(
      async () => await video.evaluate((el: HTMLVideoElement) => el.currentTime)
    )
    .toBeGreaterThan(0);
  expect(
    await page.evaluate(() => document.body.scrollWidth <= window.innerWidth)
  ).toBe(true);
});
