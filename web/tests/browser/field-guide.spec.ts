import { expect, test } from "@playwright/test";

import { PRODUCTS_BY_SLUG } from "../../lib/catalog.ts";
import { LISTED_LESSONS } from "../../lib/lessons.ts";
import { manualPath } from "../../lib/manuals.ts";
import { lessonPath, pluginPath } from "../../lib/structured-data.ts";
import { noSideScroll, runSequentially } from "./helpers.ts";

test("the field guides connect listening, studio practice and source", async ({
  page,
  request,
}) => {
  await page.goto("/learn");
  await expect(page.getByRole("heading", { level: 1 })).toHaveText(
    "Field Guides"
  );
  await expect(page.locator(".guide-card")).toHaveCount(LISTED_LESSONS.length);
  await noSideScroll(page);
  await runSequentially(LISTED_LESSONS, async ({ slug, title }) => {
    const path = lessonPath(slug);
    await expect(page.locator(`a[href="${path}"]`).first()).toBeVisible();
    await page.goto(path);
    await expect(page.getByRole("heading", { level: 1 })).toHaveText(title);
    await runSequentially(["listen", "studio", "code"], async (id) => {
      await expect(page.locator(`a[href="#${id}"]`)).toBeVisible();
      await expect(page.locator(`#${id}`)).toBeVisible();
    });
    await expect(page.locator('meta[property="og:url"]')).toHaveAttribute(
      "content",
      new RegExp(`${path}$`, "u")
    );
    await expect(page.locator('meta[property="og:image"]')).toHaveAttribute(
      "content",
      new RegExp(`${path}/share-card[.]png$`, "u")
    );
    const shareCard = await request.get(`${path}/share-card.png`);
    expect(shareCard.status(), `${path}/share-card.png`).toBe(200);
    expect(shareCard.headers()["content-type"]).toContain("image/png");
    await expect(page.locator('meta[property="og:image:alt"]')).toHaveAttribute(
      "content",
      new RegExp(PRODUCTS_BY_SLUG[slug].name, "u")
    );
    await expect(
      page.getByRole("link", { name: `Get ${PRODUCTS_BY_SLUG[slug].name}` })
    ).toHaveAttribute("href", `${pluginPath(slug)}#offer`);
    await expect(page.locator("#code pre").first()).not.toBeVisible();
    await page.locator("#code summary").first().click();
    await expect(page.locator("#code pre").first()).toContainText(";");
    await noSideScroll(page);
    await page.goto("/learn");
  });
});
for (const { slug, takes, clues } of LISTED_LESSONS) {
  test(`${slug} plays aligned examples on demand and stops when the film starts`, async ({
    page,
  }) => {
    const media: string[] = [];
    const errors: string[] = [];
    page.on("pageerror", (e) => errors.push(e.message));
    page.on("request", (r) => {
      if (/\.(?:flac|mp4|vtt)$/u.test(r.url())) {
        media.push(r.url());
      }
    });
    await page.goto(lessonPath(slug));
    const loop = page.getByRole("button", { name: "Play loop" });
    await loop.scrollIntoViewIfNeeded();
    expect(media).toEqual([]);
    await loop.click();
    const stop = page.getByRole("button", { name: "Stop loop" });
    await expect(stop).toBeVisible();
    await expect(page.locator("#listen .listen-line > div")).toHaveAttribute(
      "style",
      /scaleX\(0\./u
    );
    await runSequentially(takes, async (take, i) => {
      const button = page.getByRole("button", { name: take, exact: true });
      await button.click();
      await expect(button).toHaveAttribute("aria-pressed", "true");
      await expect(
        page.getByText(clues[i] ?? "", { exact: true })
      ).toBeVisible();
    });
    const mix = page
      .locator("#listen")
      .getByRole("switch", { name: "In the mix" });
    await expect(mix).toHaveAttribute("aria-checked", "false");
    await mix.click();
    await expect(mix).toHaveAttribute("aria-checked", "true");
    await expect(stop).toBeVisible();
    await mix.click();
    await expect(mix).toHaveAttribute("aria-checked", "false");
    expect(media.filter((s) => s.endsWith(".flac"))).toHaveLength(4);
    const backing = page.getByRole("link", { name: /Download the backing/u });
    await expect(backing).toHaveAttribute(
      "href",
      `/learn/${slug}/audio/backing.flac`
    );
    await expect(backing).toHaveAttribute(
      "download",
      `hba-${slug}-backing.flac`
    );
    await page
      .locator(".guide-film video")
      .evaluate(async (v: HTMLVideoElement) => {
        v.muted = true;
        await v.play();
      });
    await expect(loop).toBeVisible();
    await loop.click();
    await expect(stop).toBeVisible();
    expect(
      await page.locator("video").evaluate((v: HTMLVideoElement) => v.paused)
    ).toBe(true);
    await stop.click();
    expect(errors).toEqual([]);
  });
}
test("only Pole Field's lesson loads the code of its experiments", async ({
  page,
}) => {
  const scripts: string[] = [];
  page.on("response", (response) => {
    if (/\.js(?:\?|$)/u.test(response.url())) {
      scripts.push(response.url());
    }
  });
  await runSequentially(LISTED_LESSONS, async ({ slug }) => {
    scripts.length = 0;
    await page.goto(lessonPath(slug), { waitUntil: "networkidle" });
    const sources = await Promise.all(
      [...new Set(scripts)].map(async (url) => {
        const response = await page.request.get(url);
        return await response.text();
      })
    );
    expect(sources.length, slug).toBeGreaterThan(0);
    expect(
      sources.some((source) => source.includes("pole-field-experiments")),
      slug
    ).toBe(slug === "pole-field");
  });
});
test("all five Pole Field experiments work without choosing a reader role", async ({
  page,
}) => {
  const errors: string[] = [];
  page.on("pageerror", (error) => errors.push(error.message));
  await page.goto("/learn/pole-field");
  await expect(page.locator(".pf-experiments > details")).toHaveCount(5);
  const open = async (name: string) => {
    await page.getByText(name, { exact: true }).first().click();
  };
  await open("Move the filter");
  await page.getByRole("button", { name: "Hollow Phase Razor" }).click();
  await expect(
    page.getByRole("button", { exact: true, name: "Phase Razor" })
  ).toHaveAttribute("aria-pressed", "true");
  await expect(
    page.getByRole("button", { exact: true, name: "Hybrid" })
  ).toHaveAttribute("aria-pressed", "true");
  await page
    .getByRole("slider", { name: /Interactive 2D XY morph pad/iu })
    .press("ArrowRight");
  await expect(page.locator("#l3-x")).toHaveAttribute("aria-valuetext", "73%");
  await open("Shape one peak");
  const slider = page.locator("#l1-phz");
  await slider.fill("1850");
  await expect(slider).toHaveAttribute("aria-valuetext", "1850 Hz");
  await open("Follow the sweep");
  await expect(page.locator("#l2-t")).toBeVisible();
  await open("Clean up distortion");
  await page.getByRole("button", { name: "Play tone" }).click();
  await expect(page.getByRole("button", { name: "Stop tone" })).toBeVisible();
  await page.getByRole("button", { name: "Play loop" }).click();
  await expect(page.getByRole("button", { name: "Play tone" })).toBeVisible();
  await open("Borrow a sound");
  await page.getByRole("button", { name: "Glass Bell" }).click();
  await expect(page.locator("output.pf-imprint")).toHaveText("Glass Bell");
  await noSideScroll(page);
  await page.locator('a[href="/plugins/pole-field#offer"]').click();
  await expect(page.locator("#offer")).toBeVisible();
  expect(errors).toEqual([]);
});

test("a tone started again before the last stop has landed is heard", async ({
  page,
}) => {
  // WebKit reports "running" until a suspend lands, a few milliseconds after it was asked for.
  await page.addInitScript(() => {
    globalThis.AudioContext = class extends AudioContext {
      private landed: Promise<void> = Promise.resolve();
      constructor(options?: AudioContextOptions) {
        super(options);
        Reflect.set(globalThis, "__context", this);
      }
      override async suspend(): Promise<void> {
        const earlier = this.landed;
        const late = Promise.withResolvers<undefined>();
        const land = async (): Promise<void> => {
          await earlier;
          setTimeout(late.resolve, 100);
          await late.promise;
          await super.suspend();
        };
        this.landed = land();
        await this.landed;
      }
      override async resume(): Promise<void> {
        const earlier = this.landed;
        const land = async (): Promise<void> => {
          await earlier;
          await super.resume();
        };
        this.landed = land();
        await this.landed;
      }
    };
  });
  await page.goto("/learn/pole-field");
  await page.getByText("Clean up distortion", { exact: true }).first().click();
  await page.getByRole("button", { name: "Play tone" }).click();
  const stop = page.getByRole("button", { name: "Stop tone" });
  await expect(stop).toBeVisible();
  await stop.evaluate(async (button: HTMLButtonElement) => {
    button.click();
    const rendered = Promise.withResolvers<undefined>();
    setTimeout(rendered.resolve, 0);
    await rendered.promise;
    button.click();
  });
  await expect(stop).toBeVisible();
  const state = await page.evaluate(async (): Promise<string> => {
    const context: unknown = Reflect.get(globalThis, "__context");
    if (!(context instanceof AudioContext)) {
      return "none";
    }
    await Reflect.get(context, "landed");
    return context.state;
  });
  expect(state).toBe("running");
});

test("a device unable to open audio gives a clear error and lets the reader try again", async ({
  page,
}) => {
  await page.addInitScript(() => {
    Object.defineProperty(window, "AudioContext", { value: undefined });
  });
  await page.goto("/learn/pole-field");
  const play = page.getByRole("button", { name: "Play loop" });
  await play.click();
  await expect(page.locator("#listen").getByRole("alert")).toContainText(
    "audio"
  );
  await expect(play).toBeVisible();
});

test("each studio challenge is playable by ear, explains the takes and links to the right manual page", async ({
  page,
}) => {
  const errors: string[] = [];
  page.on("pageerror", (e) => errors.push(e.message));
  const media: string[] = [];
  page.on("request", (r) => {
    if (/[xyz]\.flac$/u.test(r.url())) {
      media.push(r.url());
    }
  });
  await runSequentially(LISTED_LESSONS, async ({ slug }, index) => {
    await page.goto("/learn");
    await page.locator(`a[href="${lessonPath(slug)}#practice"]`).click();
    const studio = page.locator("#practice");
    await expect(studio).toBeInViewport();
    const practice = studio.getByRole("button", { name: "Play challenge" });
    await expect(practice).toBeVisible();
    const intro = page.locator("#listen");
    await intro.getByRole("button", { name: "Play loop" }).click();
    await expect(intro.locator(".listen-line > div")).toHaveAttribute(
      "style",
      /scaleX\(0\./u
    );
    expect(media).toHaveLength(index * 3);
    await practice.click();
    await expect(
      intro.getByRole("button", { name: "Play loop" })
    ).toBeVisible();
    await expect(studio.locator(".listen-line > div")).toHaveAttribute(
      "style",
      /scaleX\(0\./u
    );
    expect(media).toHaveLength((index + 1) * 3);
    const mix = studio.getByRole("switch");
    await expect(mix).toHaveAttribute("aria-checked", "true");
    await mix.click();
    await expect(mix).toHaveAttribute("aria-checked", "false");
    await expect(studio.locator("figure")).not.toBeVisible();
    await studio.getByRole("button", { name: "Take 2" }).click();
    await studio.getByRole("button", { name: "Reveal the settings" }).click();
    await expect(studio.locator("figure")).toBeVisible();
    await expect(studio.locator("figure svg")).toHaveCount(3);
    await expect(studio.getByRole("status")).toContainText("Take 2");
    await studio.getByRole("button", { name: "Take 3" }).click();
    await expect(studio.getByRole("status")).toContainText("Take 3");
    await expect(
      studio.getByRole("button", { name: "Stop challenge" })
    ).toBeVisible();
    await noSideScroll(page);
    await studio.getByRole("button", { name: "Shuffle and retry" }).click();
    await expect(studio.locator("figure")).not.toBeVisible();
    await expect(
      studio.getByRole("button", { name: "Stop challenge" })
    ).toBeInViewport();
    await studio.getByRole("button", { name: "Stop challenge" }).click();
    await studio.locator("summary").click();
    await expect(studio.getByRole("listitem")).toHaveCount(3);
    await expect(
      studio.getByRole("link", { name: /Download MIDI/u })
    ).toHaveAttribute("href", `/learn/${slug}/part.mid`);
    await page.locator("#code summary").last().click();
    await expect(page.locator("#code .guide-trace a")).toHaveCount(2);
    await noSideScroll(page);
    const manual = studio.locator(`a[href*="${manualPath(slug)}#"]`);
    const href = await manual.getAttribute("href");
    await manual.click();
    await expect(page).toHaveURL(href ?? "");
    await expect(page.locator(new URL(page.url()).hash)).toBeVisible();
  });
  expect(errors).toEqual([]);
});
