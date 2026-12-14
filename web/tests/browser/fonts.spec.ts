import { setTimeout as sleep } from "node:timers/promises";

import { expect, test } from "@playwright/test";

// The web fonts arrive a second after the page has painted, as they do on a slow connection. Their
// fallbacks (app/font-fallbacks.css) take the room the web fonts will, so the text barely moves
// when they swap in. Google counts a page's layout shift against it above 0.1; these pages shifted
// 0.1 to 0.17 when the fallbacks were plain system fonts.
const LATE_MS = 1000;
const MOST_SHIFT = 0.05;

const PAGES = [
  "/",
  "/plugins/livecut-redux",
  "/faq",
  "/plugins/pole-field/manual",
  "/learn/pole-field",
];

for (const path of PAGES) {
  test(`nothing moves when the web fonts arrive late on ${path}`, async ({
    page,
  }) => {
    await page.route(/\.woff2$/u, async (route) => {
      await sleep(LATE_MS);
      await route.continue();
    });
    await page.addInitScript(() => {
      Reflect.set(globalThis, "__shift", 0);
      new PerformanceObserver((list) => {
        for (const entry of list.getEntries()) {
          const value: unknown = Reflect.get(entry, "value");
          if (
            Reflect.get(entry, "hadRecentInput") !== true &&
            typeof value === "number"
          ) {
            Reflect.set(
              globalThis,
              "__shift",
              Number(Reflect.get(globalThis, "__shift")) + value
            );
          }
        }
      }).observe({ buffered: true, type: "layout-shift" });
    });
    // The load event waits for the preloaded fonts, so they have arrived when it returns.
    await page.goto(path);
    await page.evaluate(async () => {
      await document.fonts.ready;
    });
    // Shifts are reported once the frame that drew them is painted, so two more frames go by.
    await page.waitForFunction(
      () => {
        const frames = Number(Reflect.get(globalThis, "__frames") ?? 0) + 1;
        Reflect.set(globalThis, "__frames", frames);
        return frames > 2;
      },
      undefined,
      { polling: "raf" }
    );
    const shift = await page.evaluate(() =>
      Number(Reflect.get(globalThis, "__shift"))
    );
    expect(
      shift,
      `${path} shifted ${shift.toFixed(3)} when its web fonts swapped in. If a stylesheet now sets a font-stretch or weight app/font-fallbacks.css has no face for, run npm run fonts:fallbacks (tests/font-fallbacks.test.ts says so too); otherwise see what moves with the layout-shift entries' sources.`
    ).toBeLessThan(MOST_SHIFT);
  });
}
