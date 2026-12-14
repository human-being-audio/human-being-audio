import { expect, test } from "@playwright/test";
import { Effect } from "effect";

import { PRODUCTS } from "../../lib/catalog.ts";
import { emailListOn } from "../../server/email-list.ts";

// A free plug-in's page: its downloads are where the list's form sits once there is a list.
const free = PRODUCTS.find((product) => product.tier === "free")?.slug ?? "";

// The site's build in CI has no email list configured: nothing may offer a list that isn't there.
test("without the email list configured, no page offers a signup or mentions the list", async ({
  request,
}) => {
  test.skip(
    Effect.runSync(emailListOn),
    "this server has the email list configured"
  );
  const pages = await Promise.all(
    ["/", "/support", "/privacy", `/plugins/${free}`].map(async (path) => {
      const response = await request.get(path);
      return { html: await response.text(), path };
    })
  );
  for (const { html, path } of pages) {
    expect(html, path).not.toContain("/api/email/subscribe");
    expect(html, path).not.toContain('id="email-title"');
  }
  const missing = await Promise.all(
    ["/email", "/email/confirm?token=x"].map(
      async (path) => await request.get(path)
    )
  );
  expect(missing.map((response) => response.status())).toEqual([404, 404]);
  const cron = await request.get("/api/email/digest");
  expect(cron.status()).toBe(200);
});
