import { expect, test } from "@playwright/test";

import { PRODUCT_SLUGS } from "../../lib/catalog.ts";
import { pluginPath } from "../../lib/structured-data.ts";

const [slug] = PRODUCT_SLUGS;

for (const viewport of [
  { height: 800, width: 1280 },
  { height: 800, width: 390 },
]) {
  test(`Tab at ${viewport.width}x${viewport.height} never lands under the buy bar or in the hidden audio player`, async ({
    page,
  }) => {
    test.setTimeout(90_000);
    await page.setViewportSize(viewport);
    await page.emulateMedia({ reducedMotion: "reduce" });
    await page.goto(pluginPath(slug));
    await expect(page.locator(".showcase[data-ready=true]")).toBeVisible();
    const hidden: string[] = [];
    let last = false;
    let stops = 0;
    while (!last) {
      // oxlint-disable-next-line no-await-in-loop -- each Tab starts from where the last one landed
      await page.keyboard.press("Tab");
      // oxlint-disable-next-line no-await-in-loop
      const at = await page.evaluate(async () => {
        // Two frames on, the page has scrolled to what the key focused.
        const drawn = Promise.withResolvers<number>();
        requestAnimationFrame(() => {
          requestAnimationFrame(drawn.resolve);
        });
        await drawn.promise;
        const focused = document.activeElement;
        const bar = document.querySelector(".buybar");
        const header = document.querySelector(".site-header");
        if (
          focused === null ||
          focused === document.body ||
          bar === null ||
          header === null
        ) {
          return null;
        }
        const box = focused.getBoundingClientRect();
        const over = bar.getBoundingClientRect();
        const shown = getComputedStyle(bar).visibility === "visible";
        // The demo's poster is taller than the room between the header and the bar on a laptop.
        const fits =
          box.height <= over.top - header.getBoundingClientRect().bottom;
        return {
          covered:
            shown && fits && !bar.contains(focused)
              ? Math.round(
                  Math.min(box.bottom, over.bottom) -
                    Math.max(box.top, over.top)
                )
              : 0,
          native: focused.closest(".showcase__native") !== null,
          what: `${focused.tagName} ${(focused.getAttribute("aria-label") ?? focused.textContent).trim().slice(0, 50)}`,
        };
      });
      if (at === null) {
        last = true;
      } else {
        stops += 1;
        if (at.covered > 0 || at.native) {
          hidden.push(
            `${at.what}: ${at.native ? "in the hidden player" : `${at.covered}px under the bar`}`
          );
        }
      }
    }
    expect(stops).toBeGreaterThan(20);
    expect(hidden).toEqual([]);
  });
}

test("a clip plays from the hidden audio player, and the player shows without JavaScript", async ({
  browser,
  page,
}) => {
  await page.goto(pluginPath(slug));
  const audio = page.locator(".showcase__native audio");
  await page.locator(".showcase__play").first().click();
  await expect(audio).toBeHidden();
  await expect
    .poll(
      async () =>
        await audio.evaluate((element: HTMLAudioElement) => element.currentTime)
    )
    .toBeGreaterThan(0.3);

  const plain = await browser.newContext({ javaScriptEnabled: false });
  const still = await plain.newPage();
  await still.goto(new URL(pluginPath(slug), page.url()).href);
  await expect(still.locator(".showcase__native audio")).toBeVisible();
  await expect(still.locator(".showcase__deck")).toBeHidden();
  await plain.close();
});
