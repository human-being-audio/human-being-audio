import { expect, test } from "@playwright/test";

import { LISTED_COURSE } from "../../lib/blind-corner.ts";
import { noSideScroll, runSequentially } from "./helpers.ts";

test.skip(
  LISTED_COURSE.length === 0,
  "Blind Corner plays plug-ins lib/listing.ts hides"
);

test("jump to the second drop, isolate a stem and take five blind trials without overlapping players", async ({
  page,
}) => {
  const errors: string[] = [];
  page.on("pageerror", (err) => errors.push(err.message));
  const audio: string[] = [];
  page.on("request", (r) => {
    if (/\.(?:flac|m4a|mp4)$/u.test(r.url())) {
      audio.push(r.url());
    }
  });
  await page.goto("/learn");
  const course = page.locator("#blind-corner");
  await expect(course).toBeVisible();
  await expect(
    course.locator("a[href^='/learn/blind-corner/']:not([download])")
  ).toHaveCount(4);
  await noSideScroll(page);
  expect(audio).toHaveLength(0);
  await course.getByRole("button", { name: /89.*Drop B/u }).click();
  await expect
    .poll(
      async () =>
        await course
          .locator("audio")
          .evaluate((a: HTMLAudioElement) => a.currentTime)
    )
    .toBeGreaterThan(123);
  await course.locator("a[href$='/bass']").click();
  const rack = page.locator("#rack");
  await rack.getByRole("button", { name: "Play stems" }).click();
  await expect(rack.locator(".listen-line > div")).toHaveAttribute(
    "style",
    /scaleX\(0\./u
  );
  await rack.getByRole("button", { name: "Sub", exact: true }).click();
  await expect(
    rack.getByRole("button", { name: "Sub", exact: true })
  ).toHaveAttribute("aria-pressed", "false");
  const testArea = page.locator("#comparison");
  await testArea.getByRole("button", { name: "Play comparison" }).click();
  await expect(rack.getByRole("button", { name: "Play stems" })).toBeVisible();
  await expect(testArea.locator(".listen-line > div")).toHaveAttribute(
    "style",
    /scaleX\(0\./u
  );
  await testArea.getByRole("switch", { name: "Isolate" }).click();
  await testArea.getByRole("switch", { name: "Mono" }).click();
  await testArea.getByRole("button", { name: "Start blind test" }).click();
  await expect(
    testArea.getByRole("switch", { name: "Isolate" })
  ).toHaveAttribute("aria-checked", "false");
  await expect(
    testArea.getByRole("button", { name: "X", exact: true })
  ).toBeVisible();
  await runSequentially([1, 2, 3, 4, 5], async (round) => {
    await expect(
      testArea.getByText(`Round ${round} of 5`, { exact: false })
    ).toBeVisible();
    await testArea.getByRole("button", { name: "A", exact: true }).click();
    await testArea.getByRole("button", { name: "B", exact: true }).click();
    await testArea.getByRole("button", { name: "X", exact: true }).click();
    await testArea.getByRole("button", { name: "X is A" }).click();
  });
  await expect(testArea.getByRole("status")).toContainText("out of 5");
  await testArea.getByRole("button", { name: "Review settings" }).click();
  await expect(
    testArea.getByRole("button", { name: "Start blind test" })
  ).toBeVisible();
  await noSideScroll(page);
  await page.locator("video").evaluate(async (v: HTMLVideoElement) => {
    v.muted = true;
    await v.play();
  });
  await expect(
    testArea.getByRole("button", { name: "Play comparison" })
  ).toBeVisible();
  expect(errors).toEqual([]);
});

test("start a blind test directly from a lesson", async ({ page }) => {
  await page.goto("/learn/blind-corner/master");
  const area = page.locator("#comparison");
  await area.getByRole("button", { name: "Start blind test" }).click();
  await expect(
    area.getByRole("button", { name: "Stop comparison" })
  ).toBeVisible();
  await expect(area.locator(".listen-line > div")).toHaveAttribute(
    "style",
    /scaleX\(0\./u
  );
  await expect(area.getByRole("switch", { name: "Isolate" })).toHaveCount(0);
  await area.getByRole("button", { name: "Stop comparison" }).click();
  await expect(area.getByRole("button", { name: "X is B" })).toBeDisabled();
  await page.getByRole("button", { name: /33.*Drop A/u }).click();
  await expect
    .poll(
      async () =>
        await page
          .locator("audio")
          .evaluate((a: HTMLAudioElement) => a.currentTime)
    )
    .toBeGreaterThan(44);
});
