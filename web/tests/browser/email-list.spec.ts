import { spawn } from "node:child_process";
import type { ChildProcess } from "node:child_process";
import { once } from "node:events";
import { createServer } from "node:net";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { expect, test } from "@playwright/test";
import type { Page } from "@playwright/test";
import { Effect } from "effect";

import { PRODUCTS } from "../../lib/catalog.ts";
import {
  confirmLink,
  DAY_MS,
  signToken,
  TOKEN_DAYS,
} from "../../lib/email-list.ts";
import { pluginPath } from "../../lib/structured-data.ts";
import { emailListOn } from "../../server/email-list.ts";
import { contrastOf, fitsTheScreen, runSequentially } from "./helpers.ts";

// A free plug-in's page: its downloads are where the list's form sits once there is a list.
const free = PRODUCTS.find((product) => product.tier === "free")?.slug;
const webDir = path.resolve(import.meta.dirname, "../..");

const TEST_LIST_ENV: Record<string, string> = {
  CRON_SECRET: "playwright-cron-secret",
  EMAIL_FROM: "Human Being Audio <news@example.test>",
  EMAIL_SIGNING_SECRET: "s".repeat(32),
  POLAR_ACCESS_TOKEN: "polar-playwright-test",
  RESEND_API_KEY: "re_playwright_test",
  RESEND_SEGMENT_ID: "segment-playwright",
};

const pickFreePort = async (): Promise<number> => {
  const server = createServer();
  server.unref();
  server.listen(0, "127.0.0.1");
  await once(server, "listening");
  const address = server.address();
  const port =
    typeof address === "object" && address !== null ? address.port : 0;
  server.close();
  await once(server, "close");
  return port;
};

const waitForServer = async (
  url: string,
  child: ChildProcess
): Promise<void> => {
  const deadline = Date.now() + 15_000;
  while (Date.now() < deadline) {
    if (child.exitCode !== null) {
      throw new Error(`Configured Next server exited with ${child.exitCode}`);
    }
    try {
      // oxlint-disable-next-line no-await-in-loop
      const response = await fetch(`${url}/email`);
      if (response.status === 200) {
        return;
      }
    } catch {
      // Server still booting.
    }
    // oxlint-disable-next-line no-await-in-loop
    await sleep(100);
  }
  throw new Error(`Timed out waiting for ${url}/email`);
};

interface FormGeometry {
  readonly belowTop: number;
  readonly buttonWidth: number;
  readonly formHeight: number;
  readonly inputLeft: number;
  readonly inputTop: number;
}

const measureGeometry = async (page: Page): Promise<FormGeometry> =>
  await page.evaluate((): FormGeometry => {
    const form = document.querySelector<HTMLElement>("form.signup");
    const input = document.querySelector<HTMLElement>(
      "form.signup input.signup__input"
    );
    const button = document.querySelector<HTMLElement>(
      "form.signup button.signup__submit"
    );
    const below = form?.nextElementSibling;
    if (
      form === null ||
      input === null ||
      button === null ||
      !(below instanceof HTMLElement)
    ) {
      throw new Error(
        "Expected signup form, input, submit button and following element"
      );
    }
    const formRect = form.getBoundingClientRect();
    const inputRect = input.getBoundingClientRect();
    const buttonRect = button.getBoundingClientRect();
    const belowRect = below.getBoundingClientRect();
    return {
      belowTop: Math.round(belowRect.top * 100) / 100,
      buttonWidth: Math.round(buttonRect.width * 100) / 100,
      formHeight: Math.round(formRect.height * 100) / 100,
      inputLeft: Math.round(inputRect.left * 100) / 100,
      inputTop: Math.round(inputRect.top * 100) / 100,
    };
  });

const hydrated = async (page: Page): Promise<void> => {
  await page.waitForFunction(
    () =>
      document.querySelector<HTMLFormElement>("form.signup")?.noValidate ===
      true
  );
};

// The site's build in CI has no email list configured: nothing may offer a list that isn't there.
test("without the email list configured, no page offers a signup or mentions the list", async ({
  request,
}) => {
  test.skip(
    Effect.runSync(emailListOn),
    "this server has the email list configured"
  );
  const pages = await Promise.all(
    [
      "/",
      "/support",
      "/privacy",
      ...(free === undefined ? [] : [pluginPath(free)]),
    ].map(async (pagePath) => {
      const response = await request.get(pagePath);
      return { html: await response.text(), path: pagePath };
    })
  );
  for (const { html, path: pagePath } of pages) {
    expect(html, pagePath).not.toContain("/api/email/subscribe");
    expect(html, pagePath).not.toContain('id="email-title"');
  }
  const missing = await Promise.all(
    ["/email", "/email/confirm?token=x"].map(
      async (pagePath) => await request.get(pagePath)
    )
  );
  expect(missing.map((response) => response.status())).toEqual([404, 404]);
  const cron = await request.get("/api/email/digest");
  expect(cron.status()).toBe(200);
});

test.describe("when the email list is configured", () => {
  let configuredUrl = "";
  let child: ChildProcess | undefined;

  test.beforeAll(async () => {
    const port = await pickFreePort();
    configuredUrl = `http://127.0.0.1:${port}`;
    const nextBin = path.join(webDir, "node_modules", ".bin", "next");
    child = spawn(
      nextBin,
      ["start", "--hostname", "127.0.0.1", "--port", String(port)],
      {
        cwd: webDir,
        env: { ...process.env, ...TEST_LIST_ENV },
        stdio: "ignore",
      }
    );
    await waitForServer(configuredUrl, child);
  });

  test.afterAll(async () => {
    if (child === undefined || child.exitCode !== null) {
      return;
    }
    child.kill("SIGTERM");
    await Promise.race([once(child, "exit"), sleep(2000)]);
    if (child.exitCode === null) {
      child.kill("SIGKILL");
    }
  });

  test("a list enabled at runtime accepts a valid link and still waits for Confirm", async ({
    page,
  }) => {
    const email = "subscriber@example.test";
    const secret = TEST_LIST_ENV.EMAIL_SIGNING_SECRET;
    await page.goto(
      confirmLink(configuredUrl, signToken(email, secret, Date.now()))
    );
    await expect(page.getByRole("button", { name: "Confirm" })).toBeVisible();
    await expect(page.locator("main")).toContainText(email);
    const past = Date.now() - (TOKEN_DAYS + 2) * DAY_MS;
    await page.goto(confirmLink(configuredUrl, signToken(email, secret, past)));
    await expect(
      page.getByRole("heading", { name: "That link has expired" })
    ).toBeVisible();
    await expect(page.getByRole("button", { name: "Confirm" })).toHaveCount(0);
    await expect(page.locator("main")).not.toContainText(email);
  });

  test("recovery explains the daily limit on both pages", async ({ page }) => {
    const check = async (route: string) => {
      await page.goto(`${configuredUrl}${route}`);
      await expect(page.locator("main")).toContainText(
        "one link per inbox per day"
      );
      await expect(page.locator("main")).toContainText("tomorrow");
    };
    await check("/email/confirm?token=broken");
    await check("/email?status=invalid");
    await check("/email?status=expired");
  });

  test("starts empty, masks input with caret preservation, completes domains, rescues typos and clears cleanly", async ({
    page,
  }) => {
    await page.goto(`${configuredUrl}/email`);
    await hydrated(page);
    await fitsTheScreen(page);

    const input = page.locator("#signup-email");
    const status = page.locator("#signup-status");
    const submit = page.locator("button.signup__submit");
    const clear = page.getByRole("button", { name: "Clear email address" });

    // Starts with an explicit empty value and helpful placeholder.
    await expect(input).toHaveValue("");
    await expect(input).toHaveAttribute("placeholder", "you@example.com");

    // Submitting empty triggers inline validation with zero network requests.
    let posts = 0;
    await page.route("**/api/email/subscribe", async (route) => {
      posts += 1;
      await route.fulfill({ json: { status: "sent" } });
    });
    await submit.click();
    await expect(status).toContainText("Enter your email address.");
    await expect(input).toHaveAttribute("aria-invalid", "true");
    await expect(input).toBeFocused();
    expect(posts).toBe(0);

    // Live masking strips spaces/punctuation, lowercases domains and prevents duplicate @.
    await input.fill("  Alex@@.GMAIL..COM ");
    await expect(input).toHaveValue("Alex@gmail.com");
    await expect(input).not.toHaveAttribute("aria-invalid", "true");

    // Clipboard paste formats unwrap cleanly.
    await input.fill("Sean <Sean@Example.TEST>");
    await expect(input).toHaveValue("Sean@example.test");
    await input.fill("  mailto:News@Example.TEST?subject=hi ");
    await expect(input).toHaveValue("News@example.test");

    // Typing a space in the middle strips the space and keeps the caret in place.
    await input.fill("alex@example.com");
    await input.evaluate((element: HTMLInputElement) => {
      element.focus();
      element.setSelectionRange(2, 2);
    });
    await page.keyboard.type(" ");
    await expect(input).toHaveValue("alex@example.com");
    const caret = await input.evaluate(
      (element: HTMLInputElement) => element.selectionStart
    );
    expect(caret).toBe(2);

    // Ghost domain completion accepts on Tab.
    await clear.click();
    await expect(input).toHaveValue("");
    await expect(input).toBeFocused();
    await input.pressSequentially("alex@gm");
    await expect(page.locator(".signup__mask-ghost")).toHaveText("ail.com");
    await page.keyboard.press("Tab");
    await expect(input).toHaveValue("alex@gmail.com");

    // Domain typo rescue offers a non-blocking one-click fix.
    await input.fill("alex@gmial.com");
    await expect(status).toContainText("Did you mean @gmail.com?");
    await page.getByRole("button", { name: "Use it" }).click();
    await expect(input).toHaveValue("alex@gmail.com");

    // Escape resets back to the empty value.
    await page.keyboard.press("Escape");
    await expect(input).toHaveValue("");
  });

  test("the empty field's example address reads at 4.5:1 in light and dark", async ({
    page,
  }) => {
    await runSequentially(["light", "dark"] as const, async (colorScheme) => {
      await page.emulateMedia({ colorScheme });
      await page.goto(`${configuredUrl}/email`);
      expect(
        await contrastOf(page.locator("#signup-email"), "::placeholder"),
        colorScheme
      ).toBeGreaterThanOrEqual(4.5);
    });
  });

  test("zero layout shift across idle, error, suggestion, optimistic pending, sent and rollback states", async ({
    page,
  }) => {
    await page.addInitScript(() => {
      Reflect.set(globalThis, "__signupShift", 0);
      new PerformanceObserver((list) => {
        for (const entry of list.getEntries()) {
          const value: unknown = Reflect.get(entry, "value");
          if (typeof value === "number") {
            Reflect.set(
              globalThis,
              "__signupShift",
              Number(Reflect.get(globalThis, "__signupShift")) + value
            );
          }
        }
      }).observe({ buffered: true, type: "layout-shift" });
    });

    await page.goto(`${configuredUrl}/email`);
    await hydrated(page);
    await page.evaluate(async () => {
      await document.fonts.ready;
    });
    await page.evaluate(() => {
      Reflect.set(globalThis, "__signupShift", 0);
    });

    const input = page.locator("#signup-email");
    const submit = page.locator("button.signup__submit");
    const status = page.locator("#signup-status");
    const baseline = await measureGeometry(page);

    const assertUnmoved = async (stage: string): Promise<void> => {
      const current = await measureGeometry(page);
      expect(current, stage).toEqual(baseline);
    };

    // Empty submit error.
    await submit.click();
    await expect(status).toContainText("Enter your email address.");
    await assertUnmoved("empty error");

    // Missing-@ error.
    await input.fill("nope");
    await submit.click();
    await expect(status).toContainText("Add an @ and domain name.");
    await assertUnmoved("missing-at error");

    // Typo suggestion.
    await input.fill("alex@gmial.com");
    await expect(status).toContainText("Did you mean @gmail.com?");
    await assertUnmoved("typo suggestion");

    // Ghost completion hint.
    await input.fill("alex@gm");
    await expect(status).toContainText("Complete @gmail.com");
    await assertUnmoved("ghost completion");

    // Optimistic pending -> settled sent.
    let gate = Promise.withResolvers<undefined>();
    let mode: "sent" | "failed" = "sent";
    await page.route("**/api/email/subscribe", async (route) => {
      await gate.promise;
      await route.fulfill(
        mode === "sent"
          ? { json: { status: "sent" }, status: 200 }
          : {
              json: {
                message: "Couldn’t send right now. Try again.",
                status: "failed",
              },
              status: 502,
            }
      );
    });

    await input.fill("alex@example.test");
    await submit.click();
    await expect(status).toContainText("Check your inbox to confirm.");
    await expect(status).toHaveAttribute("data-pending", "");
    await assertUnmoved("optimistic pending");

    gate.resolve(undefined);
    await expect(status).not.toHaveAttribute("data-pending", "");
    await assertUnmoved("settled sent");

    // Rollback error.
    gate = Promise.withResolvers<undefined>();
    mode = "failed";
    await input.fill("retry@example.test");
    await submit.click();
    await expect(status).toContainText("Check your inbox to confirm.");
    await assertUnmoved("optimistic before rollback");

    gate.resolve(undefined);
    await expect(status).toContainText("Couldn’t send right now. Try again.");
    await assertUnmoved("rollback error");

    const shift = await page.evaluate(() =>
      Number(Reflect.get(globalThis, "__signupShift"))
    );
    expect(shift).toBe(0);
  });

  test("submits optimistically with UTM source and rolls back cleanly on server failure or offline error", async ({
    page,
  }) => {
    await page.addInitScript(() => {
      const violations: string[] = [];
      Reflect.set(globalThis, "__csp", violations);
      document.addEventListener("securitypolicyviolation", (event) => {
        violations.push(event.effectiveDirective);
      });
    });

    // Land with utm_source so TrackClicks remembers it in sessionStorage.
    await page.goto(`${configuredUrl}/email?utm_source=youtube`);
    await hydrated(page);

    const input = page.locator("#signup-email");
    const submit = page.locator("button.signup__submit");
    const status = page.locator("#signup-status");

    let seenFields: Record<string, string> = {};
    let gate = Promise.withResolvers<undefined>();
    let answerKind: "ok" | "fail" | "abort" = "ok";

    await page.route("**/api/email/subscribe", async (route) => {
      const request = route.request();
      expect(request.headers().accept).toContain("application/json");
      const raw = request.postData() ?? "";
      const matches = raw.matchAll(
        /name="(?<name>[^"]+)"\r\n\r\n(?<val>[^\r]*)/gu
      );
      seenFields = Object.fromEntries(
        [...matches].map((match) => [
          match.groups?.name ?? "",
          match.groups?.val ?? "",
        ])
      );
      await gate.promise;
      if (answerKind === "abort") {
        await route.abort("failed");
        return;
      }
      await route.fulfill(
        answerKind === "ok"
          ? { json: { status: "sent" }, status: 200 }
          : {
              json: {
                message: "Couldn’t send right now. Try again.",
                status: "failed",
              },
              status: 502,
            }
      );
    });

    await input.fill("Studio@Example.TEST");
    await submit.click();

    // Immediately optimistic BEFORE the server responds!
    await expect(status).toContainText("Check your inbox to confirm.");
    await expect(status).toHaveAttribute("data-pending", "");
    await expect(submit).toHaveAccessibleName("Sent");
    await expect(input).toHaveValue("");

    gate.resolve(undefined);
    await expect(status).not.toHaveAttribute("data-pending", "");
    await expect(status).toContainText("Check your inbox to confirm.");
    expect(seenFields).toMatchObject({
      email: "studio@example.test",
      source: "youtube",
      website: "",
    });

    // Server 502 rolls back the optimistic state and restores the user's address.
    gate = Promise.withResolvers<undefined>();
    answerKind = "fail";
    await input.fill("recover@example.test");
    await submit.click();
    await expect(status).toContainText("Check your inbox to confirm.");
    await expect(input).toHaveValue("");

    gate.resolve(undefined);
    await expect(status).toContainText("Couldn’t send right now. Try again.");
    await expect(input).toHaveValue("recover@example.test");
    await expect(input).toBeFocused();
    await expect(submit).toHaveAccessibleName("Subscribe");

    // Network failure rolls back cleanly too.
    gate = Promise.withResolvers<undefined>();
    answerKind = "abort";
    await submit.click();
    await expect(status).toContainText("Check your inbox to confirm.");
    gate.resolve(undefined);
    await expect(status).toContainText("Couldn’t send right now. Try again.");
    await expect(input).toHaveValue("recover@example.test");

    const cspViolations = await page.evaluate((): string[] => {
      const stored: unknown = Reflect.get(globalThis, "__csp");
      return Array.isArray(stored) ? stored.map(String) : [];
    });
    expect(cspViolations).toEqual([]);
  });

  test("an address that failed while the next was being typed is named, and one press brings it back", async ({
    page,
  }) => {
    await page.goto(`${configuredUrl}/email`);
    await hydrated(page);
    const input = page.locator("#signup-email");
    const submit = page.locator("button.signup__submit");
    const status = page.locator("#signup-status");
    const gate = Promise.withResolvers<undefined>();
    await page.route("**/api/email/subscribe", async (route) => {
      await gate.promise;
      await route.fulfill({
        json: {
          message: "Couldn’t send right now. Try again.",
          status: "failed",
        },
        status: 502,
      });
    });

    await input.fill("first@example.test");
    await submit.click();
    await expect(status).toContainText("Check your inbox to confirm.");
    await input.pressSequentially("sec");
    gate.resolve(undefined);

    await expect(status).toContainText("Couldn’t send to first@example.test.");
    await input.pressSequentially("ond@example.test");
    await expect(input).toHaveValue("second@example.test");
    await expect(status).toContainText("Couldn’t send to first@example.test.");
    await status.getByRole("button", { name: "Put it back" }).click();
    await expect(input).toHaveValue("first@example.test");
    await expect(input).toBeFocused();
    await expect(status).not.toContainText("Couldn’t send");
  });

  test("belt and suspenders: without JavaScript, the plain form POSTs to /api/email/subscribe and redirects", async ({
    browser,
  }) => {
    const context = await browser.newContext({ javaScriptEnabled: false });
    const plain = await context.newPage();
    await plain.goto(`${configuredUrl}/email`);

    const form = plain.locator("form.signup");
    await expect(form).toHaveAttribute("action", "/api/email/subscribe");
    await expect(form).toHaveAttribute("method", "post");
    await expect(plain.locator("#signup-email")).toHaveValue("");

    // Bot trap filled -> 303 ?status=sent without touching Resend.
    await plain.evaluate(() => {
      const target = document.querySelector<HTMLFormElement>("form.signup");
      const email = document.querySelector<HTMLInputElement>("#signup-email");
      const trap = document.querySelector<HTMLInputElement>(
        'input[name="website"]'
      );
      if (target !== null && email !== null && trap !== null) {
        email.value = "nojs@example.test";
        trap.value = "bot-probe";
        target.noValidate = true;
        target.submit();
      }
    });
    await plain.waitForURL(/\/email\?status=sent$/u);
    await expect(plain.getByRole("heading", { level: 1 })).toHaveText(
      "Check your inbox"
    );

    // Bad address posted directly redirects to ?status=address with aria-invalid="true" on SSR.
    await plain.goto(`${configuredUrl}/email`);
    await plain.evaluate(() => {
      const target = document.querySelector<HTMLFormElement>("form.signup");
      const email = document.querySelector<HTMLInputElement>("#signup-email");
      if (target !== null && email !== null) {
        email.value = "not-an-address";
        target.noValidate = true;
        target.submit();
      }
    });
    await plain.waitForURL(/\/email\?status=address$/u);
    await expect(plain.locator("#signup-email")).toHaveAttribute(
      "aria-invalid",
      "true"
    );
    await expect(plain.locator("#signup-status")).toContainText(
      "That isn’t an email address."
    );

    await context.close();
  });
});
