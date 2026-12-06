import { expect, test } from "@playwright/test";

import { noSideScroll } from "./helpers.ts";

test("navigate to Field Guides hub and open Pole Field interactive masterclass", async ({
  page,
}) => {
  const errors: string[] = [];
  page.on("pageerror", (error) => {
    errors.push(error.message);
  });
  page.on("console", (message) => {
    if (message.type() === "error") {
      errors.push(message.text());
    }
  });

  await page.goto("/learn");
  await expect(page.getByRole("heading", { level: 1 })).toContainText(
    "DSP Field Guides."
  );
  await page
    .getByRole("link", { name: /Open Interactive Field Guide/iu })
    .click();
  await expect(page).toHaveURL(/\/learn\/pole-field$/u);
  await expect(page.getByRole("heading", { level: 1 })).toContainText(
    "Painting With Poles."
  );
  await expect(page.locator('meta[property="og:url"]')).toHaveAttribute(
    "content",
    /\/learn\/pole-field$/u
  );
  await expect(page.locator('meta[property="og:image:alt"]')).toHaveAttribute(
    "content",
    /^Painting With Poles/u
  );

  // Depth switcher toggles Layer 1 / Layer 2 cleanly
  await expect(
    page.getByText("Layer 1 · The Musical Ear").first()
  ).toBeVisible();
  await expect(
    page.getByText("Layer 2 · Under the Hood").first()
  ).toBeVisible();

  await page.getByRole("button", { exact: true, name: "Musician" }).click();
  await expect(
    page.getByText("Layer 1 · The Musical Ear").first()
  ).toBeVisible();
  await expect(page.getByText("Layer 2 · Under the Hood")).toHaveCount(0);

  await page.getByRole("button", { exact: true, name: "DSP Engineer" }).click();
  await expect(page.getByText("Layer 1 · The Musical Ear")).toHaveCount(0);
  await expect(
    page.getByText("Layer 2 · Under the Hood").first()
  ).toBeVisible();

  await page.getByRole("button", { exact: true, name: "Both Layers" }).click();

  // Lab 1: slider adjusts Pole Frequency live
  const poleSlider = page.locator("#l1-phz");
  await poleSlider.fill("1850");
  await expect(poleSlider).toHaveAttribute("aria-valuetext", "1850 Hz");

  // Lab 3: one-click Producer Recipe updates cube & topology, and XY Morph Pad responds to keyboard arrows
  await page.getByRole("button", { name: "Hollow Phase Razor" }).click();
  await expect(
    page.getByRole("button", { exact: true, name: "Phase Razor" })
  ).toHaveAttribute("aria-pressed", "true");
  await expect(
    page.getByRole("button", { exact: true, name: "Hybrid" })
  ).toHaveAttribute("aria-pressed", "true");
  const morphPad = page.getByRole("slider", {
    name: /Interactive 2D XY morph pad/iu,
  });
  await morphPad.focus();
  await page.keyboard.press("ArrowRight");
  await expect(page.locator("#l3-x")).toHaveAttribute("aria-valuetext", "73%");

  // Lab 4: AudioWorklet ADAA2 tone starts cleanly without minification/scope ReferenceErrors
  const adaaPlay = page.getByRole("button", { name: /Hear Aliasing A\/B/iu });
  await adaaPlay.click();
  await expect(
    page.getByRole("button", { name: /Stop Tone/iu })
  ).toHaveAttribute("aria-pressed", "true");
  await page.getByRole("button", { name: /Stop Tone/iu }).click();

  // Lab 5: live Burg LPC extraction switches targets without error
  await page.getByRole("button", { name: "Glass Bell" }).click();
  await expect(page.getByText("Lab 5 · Glass Bell (built-in)")).toBeVisible();

  // Zero horizontal overflow at current & 320px mobile width
  await noSideScroll(page);

  // Closing download CTA opens Pole Field's plug-in page directly at its downloads/offer section
  const downloadCta = page.getByRole("link", {
    name: /Download Signed macOS \/ Win \/ Linux Build/iu,
  });
  await expect(downloadCta).toHaveAttribute(
    "href",
    "/plugins/pole-field#offer"
  );
  await downloadCta.click();
  await expect(page).toHaveURL(/\/plugins\/pole-field#offer$/u);
  await expect(page.getByRole("heading", { level: 1 })).toHaveText(
    "Pole Field"
  );
  await expect(page.locator("#offer")).toBeVisible();

  expect(errors).toEqual([]);
});
