import { expect, test } from "@playwright/test";

import { emailList } from "../../lib/email-list.ts";

// The site's build in CI has no email list configured: nothing may offer a list that isn't there.
test("without the email list configured, no page offers a signup or mentions the list", async ({
  request,
}) => {
  test.skip(emailList() !== null, "this server has the email list configured");
  const pages = await Promise.all(
    ["/", "/support", "/privacy"].map(async (path) => {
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
