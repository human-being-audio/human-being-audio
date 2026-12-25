import { expect, test } from "@playwright/test";
import type { Locator, Page } from "@playwright/test";

import { PAID_PRODUCTS_LISTED } from "../../lib/listing.ts";

export interface Box {
  x: number;
  y: number;
  width: number;
  height: number;
}

// Skips a test of what only a listed paid plug-in has (its page, Buy, the bundle, Blind Corner):
// while lib/listing.ts hides the paid plug-ins the build has none of them. The pull request that
// lists them again runs it.
export const paidOnly = (): void => {
  test.skip(!PAID_PRODUCTS_LISTED, "lib/listing.ts hides the paid plug-ins");
};

export const runSequentially = async <T>(
  items: readonly T[],
  fn: (item: T, index: number) => Promise<void>,
  index = 0
): Promise<void> => {
  if (index >= items.length) {
    return;
  }
  const item = items[index];
  if (item !== undefined) {
    await fn(item, index);
  }
  await runSequentially(items, fn, index + 1);
};

// A test that opens one page per product takes longer with every product added, so its limit follows the count.
export const allowPerPage = (pages: number): void => {
  test.setTimeout(Math.max(30_000, pages * 4000));
};

// The pages read GitHub's releases again within a minute, so a release published while this run was
// building is on GitHub before it is on the page. A check against the live list is made again on a
// fresh load until the page has caught up; `again` tells the check to read the list again too.
// Not `expect().toPass()`: it gives up at the test's limit as it stood when it began.
export const onceThePageHasTheRelease = async (
  page: Page,
  check: (again: boolean) => Promise<void>,
  triesLeft = 9,
  again = false
): Promise<void> => {
  try {
    await check(again);
  } catch (error) {
    if (triesLeft === 0) {
      throw error;
    }
    // Waiting for the page costs more than the test's own limit allows, so each miss buys the next try.
    test.setTimeout(test.info().timeout + 40_000);
    await page.waitForTimeout(20_000);
    await page.reload();
    await onceThePageHasTheRelease(page, check, triesLeft - 1, true);
  }
};

export const requireViewport = (
  page: Page
): { width: number; height: number } => {
  const viewport = page.viewportSize();
  if (viewport === null) {
    throw new Error(`Expected viewport size for ${page.url()}`);
  }
  return viewport;
};

export const requireBoundingBox = async (
  locator: Locator,
  label: string
): Promise<Box> => {
  const box = await locator.boundingBox();
  if (box === null) {
    throw new Error(`Expected bounding box for ${label}`);
  }
  return box;
};

export const waitForFonts = async (page: Page): Promise<void> => {
  await page.evaluate(async () => {
    await document.fonts.ready;
  });
};

export const scrollInstant = async (
  page: Page,
  position: "middle" | "bottom"
): Promise<void> => {
  await page.evaluate((target) => {
    const top =
      target === "middle"
        ? document.documentElement.scrollHeight / 2
        : document.documentElement.scrollHeight;
    window.scrollTo({ behavior: "instant", top });
  }, position);
};

export const noSideScroll = async (page: Page): Promise<void> => {
  const viewport = requireViewport(page);
  const widths =
    test.info().project.name === "mobile"
      ? [320, 390, viewport.width]
      : [viewport.width];
  await runSequentially(widths, async (width) => {
    await page.setViewportSize({ height: viewport.height, width });
    await waitForFonts(page);
    const scrollWidth = await page.evaluate(
      () => document.documentElement.scrollWidth
    );
    expect(scrollWidth, `${page.url()} at ${width}px`).toBe(width);
  });
  await page.setViewportSize(viewport);
};

export const fitsTheScreen = async (page: Page): Promise<void> => {
  const viewport = requireViewport(page);
  const widths =
    test.info().project.name === "mobile" ? [320, 390] : [viewport.width];
  await runSequentially(widths, async (width) => {
    await page.setViewportSize({ height: 800, width });
    const scrollWidth = await page.evaluate(
      () => document.documentElement.scrollWidth
    );
    expect(scrollWidth, `${page.url()} at ${width}px`).toBe(width);
  });
};

type Rgba = readonly [number, number, number, number];

const linear = (channel: number): number => {
  const s = channel / 255;
  return s <= 0.04045 ? s / 12.92 : ((s + 0.055) / 1.055) ** 2.4;
};

const luminance = ([r, g, b]: Rgba): number =>
  0.2126 * linear(r) + 0.7152 * linear(g) + 0.0722 * linear(b);

// `top` drawn over `under`, alpha and all.
const over = (top: Rgba, under: Rgba): Rgba => {
  const alpha = top[3] + under[3] * (1 - top[3]);
  const channel = (index: 0 | 1 | 2): number =>
    alpha === 0
      ? 0
      : (top[index] * top[3] + under[index] * under[3] * (1 - top[3])) / alpha;
  return [channel(0), channel(1), channel(2), alpha];
};

// WCAG's contrast of a text, or of its placeholder, against the background colours beneath it, with
// the opacity of everything that holds it. Background images are not read.
export const contrastOf = async (
  locator: Locator,
  pseudo?: "::placeholder"
): Promise<number> => {
  const { layers, text } = await locator.evaluate((element, part) => {
    const canvas = document.createElement("canvas");
    canvas.width = 1;
    canvas.height = 1;
    const ctx = canvas.getContext("2d", { willReadFrequently: true });
    if (ctx === null) {
      throw new Error("No canvas to read colours with");
    }
    const read = (color: string): [number, number, number, number] => {
      ctx.clearRect(0, 0, 1, 1);
      ctx.fillStyle = color;
      ctx.fillRect(0, 0, 1, 1);
      const [r = 0, g = 0, b = 0, a = 0] = ctx.getImageData(0, 0, 1, 1).data;
      return [r, g, b, a / 255];
    };
    const found: {
      background: [number, number, number, number];
      opacity: number;
    }[] = [];
    for (let at: Element | null = element; at !== null; at = at.parentElement) {
      const { backgroundColor, opacity } = getComputedStyle(at);
      found.push({
        background: read(backgroundColor),
        opacity: Number(opacity),
      });
    }
    return { layers: found, text: read(getComputedStyle(element, part).color) };
  }, pseudo);
  const seen = (start: Rgba): Rgba => {
    let color = start;
    for (const { background, opacity } of layers) {
      const [r, g, b, a] = over(color, background);
      color = [r, g, b, a * opacity];
    }
    return over(color, [255, 255, 255, 1]);
  };
  const front = luminance(seen(text));
  const back = luminance(seen([0, 0, 0, 0]));
  return (Math.max(front, back) + 0.05) / (Math.min(front, back) + 0.05);
};
