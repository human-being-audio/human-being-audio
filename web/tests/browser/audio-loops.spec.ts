import { expect, test } from "@playwright/test";
import type { Page } from "@playwright/test";

import { AUDIO_DEMOS } from "../../lib/breakbone-paper.ts";
import { runSequentially } from "./helpers.ts";

interface Start {
  readonly duration: number;
  readonly offset: number;
  readonly when: number;
}

declare global {
  var loopStarts: Start[];
}

// Lets through only the audio files `ready` names, and keeps the rest back until release().
const holdAudio = async (page: Page, ready: readonly string[]) => {
  const gate = Promise.withResolvers<undefined>();
  const asked: string[] = [];
  await page.addInitScript(() => {
    globalThis.loopStarts = [];
    AudioBufferSourceNode.prototype.start = new Proxy(
      // oxlint-disable-next-line typescript/unbound-method -- the proxy calls it on the source it was called on
      AudioBufferSourceNode.prototype.start,
      {
        apply: (
          start,
          source: AudioBufferSourceNode,
          args: [number?, number?]
        ) => {
          globalThis.loopStarts.push({
            duration: source.buffer?.duration ?? 0,
            offset: args[1] ?? 0,
            when: args[0] ?? 0,
          });
          Reflect.apply(start, source, args);
        },
      }
    );
  });
  await page.route("**/*.flac", async (route) => {
    const file = route.request().url().split("/").at(-1) ?? "";
    asked.push(file);
    if (!ready.includes(file)) {
      await gate.promise;
    }
    // A request the page has given up on can't be answered.
    await route.continue().catch(() => null);
  });
  return {
    asked,
    release: () => {
      gate.resolve(undefined);
    },
  };
};

// Every source plays the frame the first one is on: they may start at any time, but `when - offset`
// is the first one's start, give or take whole turns of the loop.
const expectAligned = async (page: Page, count: number) => {
  await expect
    .poll(async () => await page.evaluate(() => globalThis.loopStarts.length))
    .toBe(count);
  const starts = await page.evaluate(() => globalThis.loopStarts);
  const [first] = starts;
  for (const { duration, offset, when } of starts) {
    const turns = (when - offset - (first?.when ?? 0)) / duration;
    const framesOff = (turns - Math.round(turns)) * duration * 48_000;
    expect(Math.abs(framesOff)).toBeLessThan(0.01);
  }
};

test("a lesson's loop plays once its first take has loaded, and the others join it in time", async ({
  page,
}) => {
  const audio = await holdAudio(page, ["a.flac"]);
  await page.goto("/learn/pole-field");
  const listen = page.locator("#listen");
  await listen.getByRole("button", { name: "Play loop" }).click();
  await expect(listen.locator(".listen-line > div")).toHaveAttribute(
    "style",
    /scaleX\(0\.[1-9]/u
  );
  await expect(listen.getByText("Loading audio…")).toBeHidden();
  expect(audio.asked[0]).toBe("a.flac");

  await listen.getByRole("switch", { name: "In the mix" }).click();
  await expect(listen.getByText("Loading audio…")).toBeVisible();
  audio.release();
  await expect(listen.getByText("Loading audio…")).toBeHidden();
  await expectAligned(page, 4);
});

test("the research bench plays the take on show first, and says so when the next one is still loading", async ({
  page,
}) => {
  const audio = await holdAudio(page, ["bb-main-snare.flac"]);
  await page.goto("/research/breakbone");
  const bench = page.locator(".codex-bench");
  await bench.getByRole("button", { name: /8 s Long-Form/u }).click();
  await bench.getByRole("button", { name: "Play Loop" }).click();
  await expect(bench.getByRole("button", { name: "Stop" })).toBeVisible();
  expect(audio.asked[0]).toBe("bb-main-snare.flac");

  await bench
    .getByRole("button", { name: "Listen to Kick ground-truth reference" })
    .click();
  await expect(bench.getByRole("button", { name: "Loading…" })).toBeVisible();
  audio.release();
  await expect(bench.getByRole("button", { name: "Stop" })).toBeVisible();
  await expectAligned(page, 17);
});

test("the stem mixer names the original mix while it stands in for stems that are loading", async ({
  page,
}) => {
  const audio = await holdAudio(page, ["mix.flac"]);
  await page.goto("/research/breakbone");
  const bench = page.locator(".codex-bench");
  await bench.getByRole("button", { name: "Play Loop" }).click();
  const now = bench.locator(".codex-transport__now");
  await expect(bench.getByRole("button", { name: "Stop" })).toBeVisible();
  await expect(now).toContainText("Original Mix · loading 8 stems");
  audio.release();
  await expect(now).toContainText("All 8 Stems Summed (Unity)");
  await expectAligned(page, 13);
});

test("the mixer's eight stems sum to the mix that stands in for them", async ({
  page,
}) => {
  await page.goto("/research/breakbone");
  for (const demo of AUDIO_DEMOS) {
    if (demo.kind !== "mixer") {
      continue;
    }
    // oxlint-disable-next-line no-await-in-loop -- there is one mixer
    const peak = await page.evaluate(
      async ({ mix, stems }) => {
        const context = new OfflineAudioContext(2, 1, 48_000);
        const decode = async (src: string) => {
          const response = await fetch(src);
          const sound = await context.decodeAudioData(
            await response.arrayBuffer()
          );
          return sound.getChannelData(0);
        };
        const [whole, ...parts] = await Promise.all(
          [mix, ...stems].map(decode)
        );
        let largest = 0;
        for (const [i, sample] of (whole ?? []).entries()) {
          let rest = sample;
          for (const part of parts) {
            rest -= part[i] ?? 0;
          }
          largest = Math.max(largest, Math.abs(rest));
        }
        return largest;
      },
      { mix: demo.mixSrc, stems: Object.values(demo.stems) }
    );
    expect(peak, "louder than a 16-bit step").toBeLessThan(2 ** -15);
  }
});

test("a bench demo that can't load its first take says so and can be tried again", async ({
  page,
}) => {
  await page.route("**/mix.flac", async (route) => {
    await route.abort();
  });
  await page.goto("/research/breakbone");
  const bench = page.locator(".codex-bench");
  await runSequentially([1, 2], async () => {
    await bench.getByRole("button", { name: "Play Loop" }).click();
    await expect(bench.locator(".codex-bench__error")).toBeVisible();
  });
});
