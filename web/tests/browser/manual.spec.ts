import { expect, test } from "@playwright/test";

import { PRODUCT_SLUGS } from "../../lib/catalog.ts";
import { plainText } from "../../lib/inline.ts";
import { manualDocument } from "../../lib/manual-document.ts";
import { manualHtml } from "../../lib/manual-html.ts";
import { manualPath } from "../../lib/manuals.ts";
import { runSequentially } from "./helpers.ts";

const words = (text: string | null): string =>
  (text ?? "").replaceAll(/\s+/gu, "");

const COPY = { newest: false, version: "9.8.7" };

test("a track example takes the player straight to a control in the closed reference", async ({
  page,
}) => {
  // Sendust: a free plug-in, listed whichever way lib/listing.ts is set.
  await page.goto("/plugins/sendust");
  await page
    .locator("#presets")
    .getByRole("link", { name: /track examples/iu })
    .click();
  await expect(page).toHaveURL(/\/plugins\/sendust\/manual#examples$/u);
  await expect(
    page
      .getByRole("navigation", { name: "Contents" })
      .getByRole("link", { name: "Track examples" })
  ).toHaveAttribute("href", "#examples");
  const examples = page.getByRole("region", { name: "Track examples" });
  await expect(examples.getByRole("heading", { level: 2 })).toBeInViewport();
  const control = examples.getByRole("link", { name: "Feedback" }).first();
  const row = page.locator("tr#param-feedback");
  await expect(row).toBeHidden();
  await control.click();
  await expect(row).toBeInViewport();
  await expect(row.getByRole("rowheader")).toHaveText("Feedback");
  await expect(row.getByRole("cell").last()).toBeInViewport({ ratio: 0.9 });
});

// Every installer carries the manual as one HTML file (factory/release/release.py manual). Without the parts
// only an installer's copy has, it must read exactly as the website's page, word for word; an installer's
// copy is that page plus those parts, and nothing else.
test("each installer's manual reads as the website's", async ({
  page,
}, testInfo) => {
  test.skip(
    testInfo.project.name !== "desktop",
    "the words are the same at any size"
  );
  await runSequentially(PRODUCT_SLUGS, async (slug) => {
    await page.goto(manualPath(slug));
    const site = words(await page.locator("main").textContent());
    await page.setContent(manualHtml(slug));
    const unpackaged = words(await page.locator("main").textContent());
    expect(unpackaged, slug).toBe(site);

    await page.setContent(manualHtml(slug, COPY));
    const packaged = words(await page.locator("main").textContent());
    const web = manualDocument(slug);
    const copy = manualDocument(slug, COPY);
    const own = copy.packaged;
    expect(own, slug).toBeDefined();
    let rest = packaged;
    for (const part of [own?.edition ?? [], own?.installed ?? []]) {
      const text = words(plainText(part));
      expect(rest, `${slug}'s copy lacks ${text}`).toContain(text);
      rest = rest.replace(text, "");
    }
    // The licence paragraph links the installed version's source rather than main's.
    for (const [index, paragraph] of copy.install.closing.entries()) {
      rest = rest.replace(
        words(plainText(paragraph)),
        words(plainText(web.install.closing[index] ?? []))
      );
    }
    expect(rest, slug).toBe(site);
  });
});
