import assert from "node:assert/strict";
import { afterEach, test } from "node:test";

import { GET as buyersCron } from "../app/api/email/buyers/route.ts";
import { POST as confirmRoute } from "../app/api/email/confirm/route.ts";
import { GET as digestCron } from "../app/api/email/digest/route.ts";
import { POST as subscribeRoute } from "../app/api/email/subscribe/route.ts";
import { PRODUCT_SLUGS } from "../lib/catalog.ts";
import { readProductChangelog } from "../lib/changelog-fs.ts";
import { previousMonth, UNSUBSCRIBE } from "../lib/digest.ts";
import type { EmailListConfig } from "../lib/email-list.ts";
import {
  addOptedInBuyers,
  createDraft,
  emailList,
  isSignupStatus,
  normalizeEmail,
  OPT_IN_FIELD,
  optedInEmails,
  sendConfirmation,
  SIGNUP_STATUSES,
  signToken,
  signupTags,
  upsertContact,
  verifyToken,
} from "../lib/email-list.ts";
import { PAID_SLUGS } from "../lib/store.ts";

const SECRET = "s".repeat(32);
const ENV: Record<string, string> = {
  CRON_SECRET: "cron-secret",
  EMAIL_FROM: "Human Being Audio <news@example.test>",
  EMAIL_POSTAL_ADDRESS: "1 Test Street, Testville",
  EMAIL_SIGNING_SECRET: SECRET,
  POLAR_ACCESS_TOKEN: "polar-test",
  RESEND_API_KEY: "re_test",
  RESEND_SEGMENT_ID: "segment-1",
};
const requireConfig = (env: Record<string, string>): EmailListConfig => {
  const config = emailList(env);
  if (config === null) {
    throw new Error("the test variables should configure the list");
  }
  return config;
};
const CONFIG = requireConfig(ENV);
const DAY = 86_400_000;
const NOW = Date.UTC(2026, 11, 6, 12);

interface Call {
  url: string;
  method: string;
  body: unknown;
  headers: Record<string, string>;
}

// A stand-in for Resend and Polar that records every request and answers from `route`.
const fake = (
  route: (call: Call) => Response = () => Response.json({ id: "x" })
): { calls: Call[]; send: typeof fetch } => {
  const calls: Call[] = [];
  const send: typeof fetch = async (input, init) => {
    const body: unknown =
      typeof init?.body === "string" ? JSON.parse(init.body) : undefined;
    const call: Call = {
      body,
      headers: Object.fromEntries(new Headers(init?.headers)),
      method: init?.method ?? "GET",
      url: input instanceof Request ? input.url : String(input),
    };
    calls.push(call);
    return await Promise.resolve(route(call));
  };
  return { calls, send };
};

const sendsNoBroadcast = (calls: readonly Call[]): void => {
  for (const call of calls) {
    assert.ok(
      !/\/broadcasts\/[^/]+\/send/u.test(call.url),
      `${call.url}: the owner sends every broadcast by hand`
    );
    assert.ok(
      !(
        typeof call.body === "object" &&
        call.body !== null &&
        "send" in call.body
      ),
      `${call.url}: a broadcast is created as a draft, never with send`
    );
  }
};

const isRecord = (input: unknown): input is Record<string, unknown> =>
  typeof input === "object" && input !== null;
const field = (input: unknown, key: string): unknown =>
  isRecord(input) ? input[key] : undefined;
const text = (input: unknown, key: string): string => {
  const found = field(input, key);
  return typeof found === "string" ? found : "";
};

const realFetch = globalThis.fetch;
const realEnv = { ...process.env };
const noop = (): void => {
  // Errors the routes log are expected here.
};
const realError = console.error;

afterEach(() => {
  globalThis.fetch = realFetch;
  console.error = realError;
  for (const key of Object.keys(ENV)) {
    if (realEnv[key] === undefined) {
      Reflect.deleteProperty(process.env, key);
    } else {
      process.env[key] = realEnv[key];
    }
  }
});

const listOn = (send?: typeof fetch): void => {
  Object.assign(process.env, ENV);
  if (send !== undefined) {
    globalThis.fetch = send;
  }
};

const listOff = (): void => {
  for (const key of Object.keys(ENV)) {
    Reflect.deleteProperty(process.env, key);
  }
};

void test("a confirmation token carries its address until it expires, and only with the right secret", () => {
  const token = signToken("a@example.test", SECRET, NOW);
  assert.deepEqual(verifyToken(token, SECRET, NOW), {
    email: "a@example.test",
    kind: "ok",
  });
  assert.deepEqual(verifyToken(token, SECRET, NOW + 3 * DAY), {
    email: "a@example.test",
    kind: "ok",
  });
  assert.deepEqual(verifyToken(token, SECRET, NOW + 4 * DAY), {
    kind: "expired",
  });
  assert.equal(
    signToken("a@example.test", SECRET, NOW + 3_600_000),
    token,
    "one day's requests make one token, so Resend's idempotency key sends one mail"
  );
});

void test("a tampered, truncated or foreign token is invalid, never confirmed", () => {
  const token = signToken("a@example.test", SECRET, NOW);
  const [address, expires, mac] = token.split(".");
  const other = Buffer.from("b@example.test").toString("base64url");
  const cases = [
    `${other}.${expires}.${mac}`,
    `${address}.${Number(expires) + DAY / 1000}.${mac}`,
    `${address}.${expires}.${mac.slice(0, -1)}${mac.endsWith("A") ? "B" : "A"}`,
    `${address}.${expires}`,
    signToken("a@example.test", "t".repeat(32), NOW),
    "",
    undefined,
    ["array"],
  ];
  for (const candidate of cases) {
    assert.deepEqual(
      verifyToken(candidate, SECRET, NOW),
      { kind: "invalid" },
      String(candidate)
    );
  }
  assert.deepEqual(
    verifyToken(`${other}.${expires}.${mac}`, SECRET, NOW + 9 * DAY),
    { kind: "invalid" },
    "a forged token is invalid even once its date has passed"
  );
});

void test("the list is off until every variable is set, and with a signing secret too short to trust", () => {
  assert.notEqual(CONFIG, null);
  assert.equal(CONFIG.segmentId, "segment-1");
  for (const key of Object.keys(ENV)) {
    assert.equal(emailList({ ...ENV, [key]: "" }), null, `${key} empty`);
    assert.equal(emailList({ ...ENV, [key]: undefined }), null, `${key} unset`);
  }
  assert.equal(emailList({ ...ENV, EMAIL_SIGNING_SECRET: "short" }), null);
  assert.equal(emailList({}), null);
});

void test("only a plain address is accepted, lower-cased", () => {
  assert.equal(
    normalizeEmail("  Someone@Example.TEST "),
    "someone@example.test"
  );
  for (const bad of [
    "",
    "no-at",
    "a@b",
    "a b@c.de",
    "a@b.c, d@e.f",
    "<a@b.cd>",
    `${"a".repeat(250)}@b.cd`,
    42,
    null,
  ]) {
    assert.equal(normalizeEmail(bad), null, String(bad));
  }
});

const order = (email: string, extra: Record<string, unknown> = {}) => ({
  custom_field_data: { [OPT_IN_FIELD]: true },
  customer: { email },
  status: "paid",
  ...extra,
});

void test("only a paid order whose buyer ticked the box adds them, once per address", () => {
  const orders = [
    order("ticked@example.test"),
    order("TICKED@example.test"),
    order("unticked@example.test", {
      custom_field_data: { [OPT_IN_FIELD]: false },
    }),
    order("missing@example.test", { custom_field_data: {} }),
    order("no-data@example.test", { custom_field_data: null }),
    order("text@example.test", {
      custom_field_data: { [OPT_IN_FIELD]: "true" },
    }),
    order("refunded@example.test", { status: "refunded" }),
    order("not-an-address"),
    { status: "paid" },
    null,
  ];
  assert.deepEqual(optedInEmails(orders), ["ticked@example.test"]);
});

void test("the daily run reads every page of recent paid orders and adds each ticked buyer, never resubscribing", async () => {
  const { calls, send } = fake((call) => {
    const url = new URL(call.url);
    if (url.pathname.endsWith("/orders/")) {
      const page = url.searchParams.get("page");
      return Response.json({
        items:
          page === "1"
            ? [order("new@example.test"), order("old@example.test")]
            : [
                order("new@example.test"),
                order("member@example.test"),
                order("quiet@example.test", { custom_field_data: {} }),
              ],
        pagination: { max_page: 2, total_count: 5 },
      });
    }
    if (
      call.method === "GET" &&
      url.pathname === "/contacts/new%40example.test"
    ) {
      return Response.json({ message: "not found" }, { status: 404 });
    }
    if (url.pathname === "/contacts/member%40example.test") {
      return Response.json({ id: "member-id" });
    }
    if (url.pathname === "/contacts/member-id/segments") {
      return Response.json({ data: [{ id: "segment-1" }], has_more: false });
    }
    if (url.pathname === "/contacts/old-id/segments" && call.method === "GET") {
      return Response.json({ data: [{ id: "other" }], has_more: false });
    }
    return Response.json({ id: "old-id" });
  });
  const result = await addOptedInBuyers(CONFIG, ENV, send, NOW);
  assert.deepEqual(result, { listed: 3, failed: 0 });
  const polar = calls.filter((call) => call.url.includes("polar.sh"));
  assert.equal(polar.length, 2);
  const query = new URL(polar[0]?.url ?? "").searchParams;
  assert.equal(query.get("status"), "paid");
  assert.equal(
    query.get("created_after"),
    new Date(NOW - 3 * DAY).toISOString()
  );
  assert.equal(polar[0]?.headers.authorization, "Bearer polar-test");
  const resend = calls
    .filter((call) => call.url.startsWith("https://api.resend.com"))
    .map((call) => `${call.method} ${new URL(call.url).pathname}`);
  assert.deepEqual(resend, [
    "GET /contacts/new%40example.test",
    "POST /contacts",
    "GET /contacts/old%40example.test",
    "GET /contacts/old-id/segments",
    "POST /contacts/old-id/segments/segment-1",
    "GET /contacts/member%40example.test",
    "GET /contacts/member-id/segments",
  ]);
  assert.deepEqual(calls.find((call) => call.url.endsWith("/contacts"))?.body, {
    email: "new@example.test",
    segments: [{ id: "segment-1" }],
    unsubscribed: false,
  });
  assert.ok(!calls.some((call) => call.method === "PATCH"));
  sendsNoBroadcast(calls);
});

void test("an address confirmed on the site rejoins even after unsubscribing", async () => {
  const { calls, send } = fake();
  await upsertContact(CONFIG, "back@example.test", { resubscribe: true }, send);
  assert.deepEqual(
    calls.map((call) => `${call.method} ${new URL(call.url).pathname}`),
    [
      "GET /contacts/back%40example.test",
      "PATCH /contacts/x",
      "GET /contacts/x/segments",
      "POST /contacts/x/segments/segment-1",
    ]
  );
  assert.deepEqual(calls[1]?.body, { unsubscribed: false });
});

void test("the confirmation mail links to the confirm page with a working token, once a day per address", async () => {
  const { calls, send } = fake();
  await sendConfirmation(
    CONFIG,
    "a@example.test",
    "https://site.test",
    send,
    NOW
  );
  await sendConfirmation(
    CONFIG,
    "a@example.test",
    "https://site.test",
    send,
    NOW + 60_000
  );
  const [first, second] = calls;
  assert.equal(first?.url, "https://api.resend.com/emails");
  assert.equal(first?.headers.authorization, "Bearer re_test");
  assert.equal(
    first?.headers["idempotency-key"],
    second?.headers["idempotency-key"]
  );
  assert.deepEqual(first?.body, second?.body);
  const body = first?.body;
  assert.deepEqual(field(body, "to"), ["a@example.test"]);
  const link = /https:\/\/site\.test\/email\/confirm\?token=\S+/u.exec(
    text(body, "text")
  )?.[0];
  assert.ok(link !== undefined, text(body, "text"));
  const token = new URL(link).searchParams.get("token");
  assert.deepEqual(verifyToken(token, SECRET, NOW), {
    email: "a@example.test",
    kind: "ok",
  });
  assert.ok(text(body, "html").includes(`href="${link}"`));
  sendsNoBroadcast(calls);
});

void test("a draft is created for the list's segment and never sent", async () => {
  const { calls, send } = fake(() => Response.json({ id: "draft-1" }));
  const id = await createDraft(
    CONFIG,
    { html: "<p>Hi</p>", subject: "Hi", text: "Hi" },
    send
  );
  assert.equal(id, "draft-1");
  assert.equal(calls.length, 1);
  assert.equal(calls[0]?.url, "https://api.resend.com/broadcasts");
  assert.deepEqual(calls[0]?.body, {
    from: ENV.EMAIL_FROM,
    html: "<p>Hi</p>",
    segment_id: "segment-1",
    subject: "Hi",
    text: "Hi",
  });
  sendsNoBroadcast(calls);
});

const cron = (path: string, authorization?: string): Request =>
  new Request(`https://site.test${path}`, {
    headers: authorization === undefined ? {} : { authorization },
  });

void test("without the list configured the scheduled routes answer 200 and call nothing", async () => {
  listOff();
  const { calls, send } = fake();
  globalThis.fetch = send;
  const responses = await Promise.all(
    [buyersCron, digestCron].map(
      async (handler) => await handler(cron("/api/email/x"))
    )
  );
  assert.deepEqual(
    responses.map((response) => response.status),
    [200, 200]
  );
  assert.equal(calls.length, 0);
});

void test("the scheduled routes refuse a missing or wrong bearer token", async () => {
  const { calls, send } = fake();
  listOn(send);
  const refusals = await Promise.all(
    [buyersCron, digestCron].flatMap((handler) =>
      [undefined, "Bearer nope", "cron-secret", "bearer cron-secret"].map(
        async (authorization) =>
          await handler(cron("/api/email/x", authorization))
      )
    )
  );
  assert.deepEqual(
    refusals.map((response) => response.status),
    Array.from({ length: 8 }, () => 401)
  );
  assert.equal(calls.length, 0);
});

void test("the daily route adds opted-in buyers when Vercel calls it", async () => {
  const { calls, send } = fake((call) =>
    call.url.includes("/orders/")
      ? Response.json({
          items: [order("buyer@example.test")],
          pagination: { max_page: 1 },
        })
      : Response.json({ id: "ok" })
  );
  listOn(send);
  const response = await buyersCron(
    cron("/api/email/buyers", "Bearer cron-secret")
  );
  assert.equal(response.status, 200);
  assert.deepEqual(await response.json(), { listed: 1, failed: 0 });
  sendsNoBroadcast(calls);
});

void test("the monthly route makes no draft for a month without releases", async () => {
  const { calls, send } = fake((call) =>
    call.url.startsWith("https://api.github.com")
      ? Response.json([])
      : Response.json({ id: "x" })
  );
  listOn(send);
  const response = await digestCron(
    cron("/api/email/digest", "Bearer cron-secret")
  );
  assert.equal(response.status, 200);
  const payload: unknown = await response.json();
  assert.equal(field(payload, "draft"), null);
  assert.ok(!calls.some((call) => call.url.includes("resend")));
});

void test("the monthly route turns last month's paid releases into one unsent draft", async () => {
  const slug = PAID_SLUGS.find(
    (candidate) => readProductChangelog(candidate).length > 0
  );
  assert.ok(slug !== undefined);
  const [latest] = readProductChangelog(slug);
  assert.ok(latest !== undefined);
  const { calls, send } = fake((call) =>
    call.url.startsWith("https://api.github.com")
      ? Response.json([
          {
            draft: false,
            prerelease: false,
            published_at: `${previousMonth()}-15T10:00:00Z`,
            tag_name: `${slug}/v${latest.version}`,
          },
        ])
      : Response.json({ id: "draft-9" })
  );
  listOn(send);
  const response = await digestCron(
    cron("/api/email/digest", "Bearer cron-secret")
  );
  assert.equal(response.status, 200);
  const payload: unknown = await response.json();
  assert.equal(field(payload, "draft"), "draft-9");
  const resend = calls.filter((call) => call.url.includes("resend"));
  assert.deepEqual(
    resend.map((call) => call.url),
    ["https://api.resend.com/broadcasts"]
  );
  assert.ok(text(resend[0]?.body, "html").includes(UNSUBSCRIBE));
  assert.ok(text(resend[0]?.body, "text").includes(latest.version));
  sendsNoBroadcast(calls);
});

void test("the monthly route makes no draft when a release's note can't be read", async () => {
  console.error = noop;
  const { calls, send } = fake((call) =>
    call.url.startsWith("https://api.github.com")
      ? Response.json([
          {
            published_at: `${previousMonth()}-15T10:00:00Z`,
            tag_name: `${PAID_SLUGS[0]}/v99.0.0`,
          },
        ])
      : Response.json({ id: "x" })
  );
  listOn(send);
  const response = await digestCron(
    cron("/api/email/digest", "Bearer cron-secret")
  );
  assert.equal(response.status, 502);
  assert.ok(!calls.some((call) => call.url.includes("resend")));
});

void test("a second press of Confirm on a new address still joins it", async () => {
  let reads = 0;
  const { calls, send } = fake((call) => {
    const { pathname } = new URL(call.url);
    if (call.method === "GET" && pathname === "/contacts/a%40example.test") {
      reads += 1;
      return reads === 1
        ? Response.json({ message: "not found" }, { status: 404 })
        : Response.json({ id: "a-id" });
    }
    if (call.method === "POST" && pathname === "/contacts") {
      return Response.json({ message: "exists" }, { status: 422 });
    }
    if (pathname === "/contacts/a-id/segments" && call.method === "GET") {
      return Response.json({ data: [{ id: "segment-1" }] });
    }
    return Response.json({ id: "ok" });
  });
  await upsertContact(CONFIG, "a@example.test", { resubscribe: true }, send);
  assert.deepEqual(
    calls.map((call) => `${call.method} ${new URL(call.url).pathname}`),
    [
      "GET /contacts/a%40example.test",
      "POST /contacts",
      "GET /contacts/a%40example.test",
      "PATCH /contacts/a-id",
      "GET /contacts/a-id/segments",
    ]
  );
});

const form = (fields: Record<string, string>, origin?: string): Request =>
  new Request("https://site.test/api/email/subscribe", {
    body: new URLSearchParams(fields),
    headers: origin === undefined ? {} : { host: "site.test", origin },
    method: "POST",
  });

const landing = (response: Response): string | null => {
  const location = response.headers.get("location");
  return location === null ? null : new URL(location).search;
};

void test("the signup form mails a confirmation and adds no one", async () => {
  const { calls, send } = fake();
  listOn(send);
  const response = await subscribeRoute(
    form({ email: "New@Example.test", website: "" }, "https://site.test")
  );
  assert.equal(response.status, 303);
  assert.equal(landing(response), "?status=sent");
  assert.deepEqual(
    calls.map((call) => call.url),
    ["https://api.resend.com/emails"]
  );
  assert.deepEqual(field(calls[0]?.body, "to"), ["new@example.test"]);
});

void test("a request to join is counted by its plug-in and link source, which reach neither the mail nor the contact, and a subscriber is counted once", async (t) => {
  const free = PRODUCT_SLUGS.find((slug) => !PAID_SLUGS.includes(slug));
  assert.ok(free !== undefined);
  let listed = false;
  const { calls, send } = fake((call) => {
    const { pathname } = new URL(call.url);
    if (call.method === "POST" && pathname === "/contacts") {
      listed = true;
    }
    if (call.method === "GET" && pathname.endsWith("/segments")) {
      return Response.json({ data: [{ id: "segment-1" }] });
    }
    return call.method === "GET" && !listed
      ? Response.json({ message: "not found" }, { status: 404 })
      : Response.json({ id: "a-id", unsubscribed: false });
  });
  listOn(send);
  const mode = process.env.NODE_ENV;
  const quiet = process.env.VERCEL_WEB_ANALYTICS_DISABLE_LOGS;
  t.after(() => {
    Object.assign(process.env, { NODE_ENV: mode });
    if (quiet !== undefined) {
      process.env.VERCEL_WEB_ANALYTICS_DISABLE_LOGS = quiet;
    }
  });
  Object.assign(process.env, { NODE_ENV: "test" });
  Reflect.deleteProperty(process.env, "VERCEL_WEB_ANALYTICS_DISABLE_LOGS");
  // Outside production and away from Vercel, the server's track() logs the event it would send.
  const logged: string[] = [];
  t.mock.method(console, "log", (...args: unknown[]) => {
    logged.push(args.map(String).join(" "));
  });
  const counted = (): string[] =>
    logged
      .filter((line) => line.includes("Track"))
      .map((line) => line.replace(/^.*Track /u, "").trim());

  const asked = await subscribeRoute(
    form({
      email: "a@example.test",
      product: free,
      source: "youtube",
      website: "",
    })
  );
  assert.equal(landing(asked), "?status=sent");
  const tags = JSON.stringify({ product: free, source: "youtube" });
  assert.deepEqual(counted(), [`"signup" with data ${tags}`]);
  const mail = JSON.stringify(calls[0]?.body);
  assert.ok(
    !mail.includes(free) && !mail.includes("youtube"),
    "the mail Resend keeps says nothing of where the signup came from"
  );
  const link = /https:\/\/site\.test\/email\/confirm\S+/u.exec(
    text(calls[0]?.body, "text")
  )?.[0];
  assert.ok(link !== undefined, "the mail carries the confirm link");
  const sent = new URL(link).searchParams;
  assert.deepEqual([...sent.keys()], ["token"]);

  const confirmed = await confirmRoute(form(Object.fromEntries(sent)));
  assert.equal(landing(confirmed), "?status=confirmed");
  const created = calls.find(
    (call) => call.method === "POST" && call.url.endsWith("/contacts")
  );
  assert.deepEqual(created?.body, {
    email: "a@example.test",
    segments: [{ id: "segment-1" }],
    unsubscribed: false,
  });
  const again = await confirmRoute(form(Object.fromEntries(sent)));
  assert.equal(landing(again), "?status=confirmed");
  assert.deepEqual(
    counted(),
    [`"signup" with data ${tags}`, `"subscribed" with data {}`],
    "a second press of Confirm adds no one and counts no one"
  );

  // A plug-in the site doesn't show or a source outside the scheme's shape is not counted.
  assert.deepEqual(signupTags("not-a-plugin", "You Tube&x=1"), {});
  assert.deepEqual(signupTags(undefined, "creator-ada"), {
    source: "creator-ada",
  });
});

// Resend holding `contact`, a member of `segments`.
const answering = (contact: unknown, segments: unknown[]): typeof fetch =>
  fake((call) => {
    const { pathname } = new URL(call.url);
    if (call.method === "GET" && pathname.endsWith("/segments")) {
      return Response.json({ data: segments });
    }
    return Response.json(contact);
  }).send;

const join = async (
  contact: unknown,
  segments: unknown[],
  resubscribe: boolean
): Promise<boolean> =>
  await upsertContact(
    CONFIG,
    "a@example.test",
    { resubscribe },
    answering(contact, segments)
  );

void test("joining the list says whether the address was added: new, unsubscribed or missing from the segment, not already on it", async () => {
  const on = [{ id: "segment-1" }];
  assert.equal(await join({ id: "x", unsubscribed: false }, on, true), false);
  assert.equal(await join({ id: "x", unsubscribed: true }, on, true), true);
  assert.equal(await join({ id: "x", unsubscribed: false }, [], true), true);
  assert.equal(
    await join({ id: "x", unsubscribed: true }, on, false),
    false,
    "a buyer's checkbox undoes no unsubscribe"
  );
});

void test("the signup form drops bots, refuses other sites and names a bad address", async () => {
  const { calls, send } = fake();
  listOn(send);
  const trapped = await subscribeRoute(
    form({ email: "bot@example.test", website: "x" })
  );
  assert.equal(landing(trapped), "?status=sent");
  const bare = await subscribeRoute(form({ email: "bot@example.test" }));
  assert.equal(landing(bare), "?status=sent");
  const foreign = await subscribeRoute(
    form({ email: "a@example.test", website: "" }, "https://elsewhere.test")
  );
  assert.equal(foreign.status, 403);
  const bad = await subscribeRoute(form({ email: "nope", website: "" }));
  assert.equal(landing(bad), "?status=address");
  assert.equal(calls.length, 0);
});

void test("a failed confirmation mail says so instead of claiming it was sent", async () => {
  console.error = noop;
  listOn(fake(() => new Response("down", { status: 500 })).send);
  const response = await subscribeRoute(
    form({ email: "a@example.test", website: "" })
  );
  assert.equal(landing(response), "?status=failed");
});

void test("without the list configured the signup and confirm routes are not there", async () => {
  listOff();
  const signup = await subscribeRoute(
    form({ email: "a@example.test", website: "" })
  );
  assert.equal(signup.status, 404);
  const confirm = await confirmRoute(form({ token: "x" }));
  assert.equal(confirm.status, 404);
});

void test("only a valid token from the mail joins the list", async () => {
  const { calls, send } = fake((call) =>
    call.method === "GET"
      ? Response.json({ message: "not found" }, { status: 404 })
      : Response.json({ id: "ok" })
  );
  listOn(send);
  const expired = await confirmRoute(
    form({ token: signToken("a@example.test", SECRET, Date.now() - 9 * DAY) })
  );
  assert.equal(landing(expired), "?status=expired");
  const forged = await confirmRoute(
    form({ token: signToken("a@example.test", "t".repeat(32)) })
  );
  assert.equal(landing(forged), "?status=invalid");
  assert.equal(calls.length, 0);
  const good = await confirmRoute(
    form({ token: signToken("a@example.test", SECRET) })
  );
  assert.equal(landing(good), "?status=confirmed");
  assert.deepEqual(
    calls.map((call) => `${call.method} ${new URL(call.url).pathname}`),
    ["GET /contacts/a%40example.test", "POST /contacts"]
  );
});

void test("the /email page reads only a status the signup and confirm routes send", () => {
  for (const status of SIGNUP_STATUSES) {
    assert.ok(isSignupStatus(status), status);
  }
  for (const other of [
    undefined,
    null,
    "",
    "Sent",
    "ok",
    "toString",
    ["sent"],
    { status: "sent" },
  ]) {
    assert.equal(isSignupStatus(other), false, JSON.stringify(other));
  }
});
