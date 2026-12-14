import { readFileSync } from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { expect, test } from "@playwright/test";
import type { Page } from "@playwright/test";

import {
  FALLBACK_STYLESHEET,
  fallbacksOf,
  fontFaceRules,
} from "../../lib/font-fallbacks.ts";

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

const web = path.resolve(import.meta.dirname, "../..");
const ANDROID_SANS = "Anybody Roboto Fallback";
// Android's own Droid Sans Mono isn't here, but Courier New (macOS) and Liberation Mono (Ubuntu) are,
// with its advance.
const ON_ANDROID = new Set([ANDROID_SANS, "Martian Mono Droid Fallback"]);

// Android has none of the local fonts the other fallbacks name, so there Chrome draws the Roboto
// faces. This browser has no Roboto either: it gets the file they were measured on, drawn as
// Android's Chrome draws its own Roboto, and finds none of the others' local fonts.
const asOnAndroid = async (page: Page): Promise<void> => {
  const roboto = readFileSync(
    path.join(
      web,
      "node_modules/@fontsource-variable/roboto/files/roboto-latin-standard-normal.woff2"
    )
  ).toString("base64");
  const faces = fontFaceRules(
    readFileSync(path.join(web, "app", FALLBACK_STYLESHEET), "utf-8")
  )
    .filter((rule) => rule.get("font-family") === ANDROID_SANS)
    .map((rule) => ({
      ascentOverride: rule.get("ascent-override") ?? "normal",
      descentOverride: rule.get("descent-override") ?? "normal",
      lineGapOverride: rule.get("line-gap-override") ?? "normal",
      sizeAdjust: rule.get("size-adjust") ?? "100%",
      stretch: rule.get("font-stretch") ?? "100%",
      weight: rule.get("font-weight") ?? "400",
    }));
  // A face made from bytes is loaded before the page draws, as a local() font is.
  await page.addInitScript(
    (font) => {
      const bytes = Uint8Array.from(
        atob(font.data),
        (c) => c.codePointAt(0) ?? 0
      );
      for (const descriptors of font.faces) {
        document.fonts.add(new FontFace(font.family, bytes, descriptors));
      }
    },
    { data: roboto, faces, family: ANDROID_SANS }
  );
  const elsewhere = [
    ...fallbacksOf("Anybody"),
    ...fallbacksOf("Martian Mono"),
  ].filter((name) => !ON_ANDROID.has(name));
  await page.route(/\/_next\/static\/.+\.css$/u, async (route) => {
    const response = await route.fetch();
    const served = await response.text();
    const css = served.replaceAll(
      new RegExp(
        `(font-family:\\s*"?(?:${elsewhere.join("|")})"?;\\s*src:)[^;]+`,
        "gu"
      ),
      '$1local("Not On Android")'
    );
    await route.fulfill({ body: css, response });
  });
};

// The fonts that draw the page's first heading, as Chrome reports them: family, and whether it came
// from the page rather than the system.
const headingFonts = async (page: Page): Promise<string[]> => {
  const session = await page.context().newCDPSession(page);
  await session.send("DOM.enable");
  await session.send("CSS.enable");
  const { root } = await session.send("DOM.getDocument");
  const { nodeId } = await session.send("DOM.querySelector", {
    nodeId: root.nodeId,
    selector: "h1",
  });
  const { fonts } = await session.send("CSS.getPlatformFontsForNode", {
    nodeId,
  });
  await session.detach();
  return fonts.map(
    (font) => `${font.familyName}${font.isCustomFont ? " (page)" : ""}`
  );
};

const shiftWhenFontsArriveLate = async (
  page: Page,
  url: string,
  whileLate: (page: Page) => Promise<void>
): Promise<number> => {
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
  await page.goto(url, { waitUntil: "domcontentloaded" });
  await whileLate(page);
  // The load event waits for the preloaded fonts, so they have arrived when it returns.
  await page.waitForLoadState("load");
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
  return await page.evaluate(() => Number(Reflect.get(globalThis, "__shift")));
};

const tooMuch = (url: string, shift: number): string =>
  `${url} shifted ${shift.toFixed(3)} when its web fonts swapped in. If a stylesheet now sets a font-stretch or weight app/font-fallbacks.css has no face for, run npm run fonts:fallbacks (tests/font-fallbacks.test.ts says so too); otherwise see what moves with the layout-shift entries' sources.`;

for (const url of PAGES) {
  test(`nothing moves when the web fonts arrive late on ${url}`, async ({
    page,
  }) => {
    const shift = await shiftWhenFontsArriveLate(page, url, async () => {});
    expect(shift, tooMuch(url, shift)).toBeLessThan(MOST_SHIFT);
  });

  test(`nothing moves on Android when the web fonts arrive late on ${url}`, async ({
    page,
  }) => {
    await asOnAndroid(page);
    const shift = await shiftWhenFontsArriveLate(page, url, async (late) => {
      expect(
        new Set(await headingFonts(late)),
        `Until Anybody arrives, ${url}'s heading should be drawn in Roboto (${ANDROID_SANS}), as on Android`
      ).toEqual(new Set(["Roboto (page)"]));
    });
    expect(shift, tooMuch(url, shift)).toBeLessThan(MOST_SHIFT);
  });
}
