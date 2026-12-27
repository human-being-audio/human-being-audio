import assert from "node:assert/strict";
import { once } from "node:events";
import { test } from "node:test";

import { Duration, Effect, Fiber, Layer } from "effect";
import { FetchHttpClient } from "effect/http";
import { TestClock } from "effect/testing";

import * as buyersRoute from "../app/api/email/buyers/route.ts";
import * as digestRoute from "../app/api/email/digest/route.ts";
import { PRODUCT_SLUGS } from "../lib/catalog.ts";
import { readProductChangelog } from "../lib/changelog-fs.ts";
import { UNSUBSCRIBE } from "../lib/digest.ts";
import type { BuyerOrder } from "../lib/email-list.ts";
import {
  isSignupStatus,
  normalizeEmail,
  OPT_IN_FIELD,
  optedInEmails,
  SIGNUP_STATUSES,
  signToken,
  signupTags,
  verifyToken,
  withoutAddresses,
} from "../lib/email-list.ts";
import { PAID_SLUGS } from "../lib/store.ts";
import { analyticsWith } from "../server/analytics.ts";
import {
  addOptedInBuyers,
  confirm,
  digestDraft,
  emailListOn,
  subscribe,
  tokenCheck,
} from "../server/email-list.ts";
import { GithubLive } from "../server/github.ts";
import { PolarLive } from "../server/polar.ts";
import { Resend, ResendLive } from "../server/resend.ts";
import type { FetchCall } from "./effect.ts";
import {
  after,
  capturedLogs,
  environment,
  fakeFetch,
  runWith,
} from "./effect.ts";

const SECRET = "s".repeat(32);
const ENV: Record<string, string> = {
  CRON_SECRET: "cron-secret",
  EMAIL_FROM: "Human Being Audio <news@example.test>",
  EMAIL_SIGNING_SECRET: SECRET,
  POLAR_ACCESS_TOKEN: "polar-test",
  RESEND_API_KEY: "re_test",
  RESEND_SEGMENT_ID: "segment-1",
};
const DAY = 86_400_000;
const NOW = Date.UTC(2026, 11, 6, 12);

// The list's services on a Resend, Polar and GitHub that answer `answer`: no request leaves the
// test, and every count and log line is kept.
const listOn = (
  answer: Parameters<typeof fakeFetch>[0] = () => Response.json({ id: "x" }),
  variables: Record<string, string> = ENV
) => {
  const fetch = fakeFetch(answer);
  const logs = capturedLogs();
  const counted: [string, unknown][] = [];
  const layer = Layer.mergeAll(
    GithubLive,
    PolarLive,
    ResendLive,
    analyticsWith(async (event, properties) => {
      counted.push([event, properties]);
      await Promise.resolve();
    })
  ).pipe(
    Layer.provideMerge(
      Layer.mergeAll(
        FetchHttpClient.layer,
        fetch.layer,
        environment(variables),
        logs.layer
      )
    )
  );
  return { calls: fetch.calls, counted, layer, logs: logs.logs };
};

// A program at `time` on the test clock. Outside `after`, so the clock is set before it moves.
const at =
  (time: number) =>
  <A, E, R>(effect: Effect.Effect<A, E, R>): Effect.Effect<A, E, R> =>
    TestClock.setTime(time).pipe(Effect.andThen(effect));

const asked = (calls: readonly FetchCall[]): string[] =>
  calls.map(
    ({ request }) => `${request.method} ${new URL(request.url).pathname}`
  );

const toResend = (calls: readonly FetchCall[]): FetchCall[] =>
  calls.filter(({ request }) =>
    request.url.startsWith("https://api.resend.com/")
  );

const bodyOf = async (call: FetchCall | undefined): Promise<unknown> => {
  assert.ok(call !== undefined, "the request was made");
  return (await call.request.clone().json()) as unknown;
};

const isRecord = (input: unknown): input is Record<string, unknown> =>
  typeof input === "object" && input !== null;
const field = (input: unknown, key: string): unknown =>
  isRecord(input) ? input[key] : undefined;
const text = (input: unknown, key: string): string => {
  const found = field(input, key);
  return typeof found === "string" ? found : "";
};

const sendsNoBroadcast = async (calls: readonly FetchCall[]): Promise<void> => {
  const bodies = await Promise.all(
    calls.map(async ({ request }) => await request.clone().text())
  );
  for (const [index, { request }] of calls.entries()) {
    assert.ok(
      !/\/broadcasts\/[^/]+\/send/u.test(request.url),
      `${request.url}: the owner sends every broadcast by hand`
    );
    const body = bodies[index] ?? "";
    const parsed: unknown = body.length === 0 ? {} : JSON.parse(body);
    assert.ok(
      !(isRecord(parsed) && "send" in parsed),
      `${request.url}: a broadcast is created as a draft, never with send`
    );
  }
};

const notFound = () =>
  Response.json(
    { message: "Contact not found", name: "not_found" },
    { status: 404 }
  );

const rateLimited = (retryAfter?: string) =>
  Response.json(
    { message: "Too many requests", name: "rate_limit_exceeded" },
    {
      headers: retryAfter === undefined ? {} : { "Retry-After": retryAfter },
      status: 429,
    }
  );

const post = (
  path: string,
  fields: Record<string, string>,
  headers: Record<string, string> = {}
): Request =>
  new Request(`https://site.test${path}`, {
    body: new URLSearchParams(fields),
    headers,
    method: "POST",
  });

const signup = (
  fields: Record<string, string>,
  headers?: Record<string, string>
) =>
  subscribe(post("/api/email/subscribe", fields, headers)).pipe(
    after("1 second")
  );

const confirming = (token: string) =>
  confirm(post("/api/email/confirm", { token }));

const cron = (path: string, authorization?: string): Request =>
  new Request(`https://site.test${path}`, {
    headers: authorization === undefined ? {} : { authorization },
  });

const daily = (authorization = "Bearer cron-secret") =>
  addOptedInBuyers(cron("/api/email/buyers", authorization));

const monthly = (authorization = "Bearer cron-secret") =>
  digestDraft(cron("/api/email/digest", authorization));

const landing = (response: Response): string | null => {
  const location = response.headers.get("location");
  return location === null ? null : new URL(location).search;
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

const buyer = (
  email: string | null,
  extra: Partial<BuyerOrder> = {}
): BuyerOrder => ({
  custom_field_data: { [OPT_IN_FIELD]: true },
  customer: { email },
  status: "paid",
  ...extra,
});

void test("only a paid order whose buyer ticked the box adds them, once per address", () => {
  const orders = [
    buyer("ticked@example.test"),
    buyer("TICKED@example.test"),
    buyer("unticked@example.test", {
      custom_field_data: { [OPT_IN_FIELD]: false },
    }),
    buyer("missing@example.test", { custom_field_data: {} }),
    buyer("no-data@example.test", { custom_field_data: undefined }),
    buyer("text@example.test", {
      custom_field_data: { [OPT_IN_FIELD]: "true" },
    }),
    buyer("refunded@example.test", { status: "refunded" }),
    buyer("not-an-address"),
    buyer(null),
    { ...buyer(null), customer: {} },
  ];
  assert.deepEqual(optedInEmails(orders), ["ticked@example.test"]);
});

void test("a vendor's words lose every address before they reach a log line", () => {
  assert.equal(
    withoutAddresses(
      'Invalid `to` field: A.B+c@Example.test; GET /contacts/a%40example.test "<html>a@ex'
    ),
    'Invalid `to` field: <address>; GET /contacts/<address> "<html><address>'
  );
  assert.equal(withoutAddresses("Too many requests"), "Too many requests");
});

void test("the list is on only with every variable set, and the confirm page knows a token only then", async () => {
  assert.equal(await runWith(listOn().layer, emailListOn), true);
  assert.equal(await runWith(listOn(undefined, {}).layer, emailListOn), false);
  const token = signToken("a@example.test", SECRET, NOW);
  assert.deepEqual(
    await runWith(listOn().layer, tokenCheck(token).pipe(at(NOW))),
    { email: "a@example.test", kind: "ok" }
  );
  assert.deepEqual(
    await runWith(listOn().layer, tokenCheck(token).pipe(at(NOW + 4 * DAY))),
    { kind: "expired" }
  );
  assert.deepEqual(
    await runWith(listOn(undefined, {}).layer, tokenCheck(token)),
    { kind: "invalid" }
  );
});

const polarOrder = (email: string, extra: Record<string, unknown> = {}) => ({
  checkout_id: "c1",
  currency: "usd",
  custom_field_data: { [OPT_IN_FIELD]: true },
  customer: { created_at: "2026-12-05T00:00:00Z", email },
  metadata: {},
  net_amount: 4900,
  refunded_amount: 0,
  status: "paid",
  ...extra,
});

const orderPage = (items: unknown[], maxPage = 1) =>
  Response.json({
    items,
    pagination: { max_page: maxPage, total_count: items.length },
  });

const isPolar = (request: Request) => request.url.includes("polar.sh");

void test("the daily run reads every page of recent paid orders and adds each ticked buyer, never resubscribing", async () => {
  const list = listOn((request) => {
    const url = new URL(request.url);
    if (isPolar(request)) {
      return url.searchParams.get("page") === "1"
        ? orderPage(
            [polarOrder("new@example.test"), polarOrder("old@example.test")],
            2
          )
        : orderPage(
            [
              polarOrder("new@example.test"),
              polarOrder("member@example.test"),
              polarOrder("quiet@example.test", { custom_field_data: {} }),
            ],
            2
          );
    }
    if (
      request.method === "GET" &&
      url.pathname === "/contacts/new%40example.test"
    ) {
      return notFound();
    }
    if (url.pathname === "/contacts/member%40example.test") {
      return Response.json({ id: "member-id" });
    }
    if (url.pathname === "/contacts/member-id/segments") {
      return Response.json({ data: [{ id: "segment-1" }], has_more: false });
    }
    if (
      url.pathname === "/contacts/old-id/segments" &&
      request.method === "GET"
    ) {
      return Response.json({ data: [{ id: "other" }], has_more: false });
    }
    return Response.json({ id: "old-id" });
  });
  const response = await runWith(list.layer, daily().pipe(at(NOW)));
  assert.equal(response.status, 200);
  assert.deepEqual(await response.json(), { listed: 3, failed: 0 });
  const polar = list.calls.filter(({ request }) => isPolar(request));
  assert.equal(polar.length, 2);
  const query = new URL(polar[0]?.request.url ?? "").searchParams;
  assert.deepEqual(
    [...query],
    [
      ["created_after", new Date(NOW - 3 * DAY).toISOString()],
      ["limit", "100"],
      ["page", "1"],
      ["status", "paid"],
    ]
  );
  assert.equal(
    polar[0]?.request.headers.get("authorization"),
    "Bearer polar-test"
  );
  assert.deepEqual(asked(toResend(list.calls)), [
    "GET /contacts/new%40example.test",
    "POST /contacts",
    "GET /contacts/old%40example.test",
    "GET /contacts/old-id/segments",
    "POST /contacts/old-id/segments/segment-1",
    "GET /contacts/member%40example.test",
    "GET /contacts/member-id/segments",
  ]);
  assert.equal(
    await list.calls
      .find(({ request }) => request.url.endsWith("/contacts"))
      ?.request.clone()
      .text(),
    JSON.stringify({
      email: "new@example.test",
      segments: [{ id: "segment-1" }],
      unsubscribed: false,
    })
  );
  assert.ok(!list.calls.some(({ request }) => request.method === "PATCH"));
  await sendsNoBroadcast(list.calls);
});

void test("the daily run asks Polar for 50 pages at most", async () => {
  const list = listOn(() => orderPage([], 60));
  const response = await runWith(list.layer, daily());
  assert.deepEqual(await response.json(), { listed: 0, failed: 0 });
  assert.equal(list.calls.length, 50);
});

void test("the daily run answers 502 when Polar's orders can't be read, and asks Resend nothing", async () => {
  const list = listOn(() =>
    Response.json({ detail: "Unauthorized" }, { status: 401 })
  );
  const response = await runWith(list.layer, daily());
  assert.equal(response.status, 502);
  assert.deepEqual(await response.json(), {
    error: "Polar orders unavailable",
  });
  assert.equal(toResend(list.calls).length, 0);
  assert.equal(list.logs.length, 1);
});

void test("one buyer Resend can't add doesn't stop the rest, and the run answers 502 with both counts", async () => {
  const list = listOn((request) => {
    const { pathname } = new URL(request.url);
    if (isPolar(request)) {
      return orderPage([
        polarOrder("broken@example.test"),
        polarOrder("member@example.test"),
      ]);
    }
    if (pathname === "/contacts/broken%40example.test") {
      return Response.json({ message: "bad" }, { status: 422 });
    }
    if (pathname.endsWith("/segments")) {
      return Response.json({ data: [{ id: "segment-1" }] });
    }
    return Response.json({ id: "member-id" });
  });
  const response = await runWith(list.layer, daily());
  assert.equal(response.status, 502);
  assert.deepEqual(await response.json(), { listed: 1, failed: 1 });
  assert.deepEqual(asked(toResend(list.calls)), [
    "GET /contacts/broken%40example.test",
    "GET /contacts/member%40example.test",
    "GET /contacts/member-id/segments",
  ]);
});

void test("Resend's 429 is asked again 1.1 s later on the test clock, and three of them fail the buyer", async () => {
  const list = listOn((request) =>
    isPolar(request)
      ? orderPage([polarOrder("member@example.test")])
      : rateLimited("1")
  );
  const started = performance.now();
  const response = await runWith(
    list.layer,
    Effect.gen(function* () {
      const fiber = yield* Effect.forkChild(daily());
      yield* TestClock.adjust("1099 millis");
      const early = toResend(list.calls).length;
      yield* TestClock.adjust("1 millis");
      const second = toResend(list.calls).length;
      yield* TestClock.adjust("1100 millis");
      const answered = yield* Fiber.join(fiber);
      assert.deepEqual([early, second], [1, 2]);
      return answered;
    })
  );
  assert.ok(performance.now() - started < 1000, "the test waited in real time");
  assert.equal(toResend(list.calls).length, 3, "the first ask and two more");
  assert.equal(response.status, 502);
  assert.deepEqual(await response.json(), { listed: 0, failed: 1 });
  assert.match(list.logs[0]?.text ?? "", /ResendRefused.* 429 /u);
});

void test("a 429 then an answer sends the confirmation after 1.1 s, and the visitor hears it was sent", async () => {
  const list = listOn((_, call) =>
    call === 1 ? rateLimited() : Response.json({ id: "mail-1" })
  );
  const { asked: early, response } = await runWith(
    list.layer,
    Effect.gen(function* () {
      const fiber = yield* Effect.forkChild(
        signup({ email: "a@example.test", website: "" })
      );
      yield* TestClock.adjust("1099 millis");
      const before = list.calls.length;
      yield* TestClock.adjust("1 millis");
      return { asked: before, response: yield* Fiber.join(fiber) };
    })
  );
  assert.equal(early, 1, "no second ask before 1.1 s");
  assert.equal(list.calls.length, 2);
  assert.equal(landing(response), "?status=sent");
});

void test(
  "a Retry-After longer than the list waits is not waited for",
  {
    timeout: 5000,
  },
  async () => {
    const list = listOn(() => rateLimited("30"));
    const response = await runWith(
      list.layer,
      signup({ email: "a@example.test", website: "" })
    );
    assert.equal(landing(response), "?status=failed");
    assert.equal(list.calls.length, 1);
  }
);

void test("a change to a contact is sent again only after a 429, a read after any passing failure", async () => {
  const list = listOn((request, call) => {
    const { pathname } = new URL(request.url);
    if (request.method === "GET" && pathname === "/contacts/a%40example.test") {
      return call === 1
        ? new Response("down", { status: 503 })
        : Response.json({ id: "a-id" });
    }
    return new Response("down", { status: 503 });
  });
  const response = await runWith(
    list.layer,
    confirming(signToken("a@example.test", SECRET, NOW)).pipe(
      after("10 seconds"),
      at(NOW)
    )
  );
  assert.equal(landing(response), "?status=failed");
  assert.deepEqual(asked(list.calls), [
    "GET /contacts/a%40example.test",
    "GET /contacts/a%40example.test",
    "PATCH /contacts/a-id",
  ]);
});

void test("a Resend that never answers is given up after 10 seconds, its retries included", async () => {
  const list = listOn(async (request) => {
    await once(request.signal, "abort");
    throw new Error("aborted");
  });
  const { early, response } = await runWith(
    list.layer,
    Effect.gen(function* () {
      const fiber = yield* Effect.forkChild(
        signup({ email: "a@example.test", website: "" })
      );
      yield* TestClock.adjust("9999 millis");
      const pending = fiber.pollUnsafe();
      yield* TestClock.adjust("1 millis");
      return { early: pending, response: yield* Fiber.join(fiber) };
    })
  );
  assert.equal(early, undefined, "still waiting on Resend at 9.999 s");
  assert.equal(landing(response), "?status=failed");
  assert.equal(list.calls.length, 1);
});

const upsert = (email: string, resubscribe: boolean) =>
  Effect.gen(function* () {
    const resend = yield* Resend;
    return yield* resend.upsertContact(email, { resubscribe });
  });

void test("an address confirmed on the site rejoins even after unsubscribing", async () => {
  const list = listOn();
  await runWith(list.layer, upsert("back@example.test", true));
  assert.deepEqual(asked(list.calls), [
    "GET /contacts/back%40example.test",
    "PATCH /contacts/x",
    "GET /contacts/x/segments",
    "POST /contacts/x/segments/segment-1",
  ]);
  assert.deepEqual(await bodyOf(list.calls[1]), { unsubscribed: false });
});

// Resend holding `contact`, a member of `segments`.
const holding = (contact: unknown, segments: unknown[]) =>
  listOn((request) =>
    request.method === "GET" && request.url.endsWith("/segments")
      ? Response.json({ data: segments })
      : Response.json(contact)
  );

const join = async (contact: unknown, segments: unknown[], again: boolean) =>
  await runWith(
    holding(contact, segments).layer,
    upsert("a@example.test", again)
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

void test("a second press of Confirm on a new address still joins it", async () => {
  let reads = 0;
  const list = listOn((request) => {
    const { pathname } = new URL(request.url);
    if (request.method === "GET" && pathname === "/contacts/a%40example.test") {
      reads += 1;
      return reads === 1 ? notFound() : Response.json({ id: "a-id" });
    }
    if (request.method === "POST" && pathname === "/contacts") {
      return Response.json({ message: "exists" }, { status: 422 });
    }
    if (pathname === "/contacts/a-id/segments" && request.method === "GET") {
      return Response.json({ data: [{ id: "segment-1" }] });
    }
    return Response.json({ id: "ok" });
  });
  assert.equal(
    await runWith(list.layer, upsert("a@example.test", true)),
    false
  );
  assert.deepEqual(asked(list.calls), [
    "GET /contacts/a%40example.test",
    "POST /contacts",
    "GET /contacts/a%40example.test",
    "PATCH /contacts/a-id",
    "GET /contacts/a-id/segments",
  ]);
});

// A request's body is read once: each press is its own request.
const ask = () => signup({ email: "A@example.test", website: "" });

void test("the confirmation mail links to the confirm page with a working token, once a day per address", async () => {
  const list = listOn();
  await runWith(list.layer, ask().pipe(at(NOW)));
  await runWith(list.layer, ask().pipe(at(NOW + 60_000)));
  const [first, second] = list.calls;
  assert.equal(first?.request.url, "https://api.resend.com/emails");
  assert.equal(first?.request.headers.get("authorization"), "Bearer re_test");
  const key = first?.request.headers.get("idempotency-key");
  assert.match(key ?? "", /^confirm\/[0-9a-f]{64}\/\d+$/u);
  assert.equal(key, second?.request.headers.get("idempotency-key"));
  const body = await bodyOf(first);
  assert.deepEqual(body, await bodyOf(second));
  assert.deepEqual(
    Object.keys(isRecord(body) ? body : {}),
    ["from", "html", "subject", "text", "to"],
    "Resend is sent the body it always was, key for key"
  );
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
  await sendsNoBroadcast(list.calls);
});

// Resend's idempotency keys, as its documentation has them: a key's first mail is sent, the same
// mail again is answered as sent, and a different one is refused.
const resendWithKeys = () => {
  const sent = new Map<string, string>();
  const list = listOn(async (request) => {
    const key = request.headers.get("idempotency-key") ?? "";
    const body = await request.clone().text();
    const first = sent.get(key);
    if (first !== undefined && first !== body) {
      return Response.json(
        {
          message:
            "This idempotency key has been used with this HTTP method and endpoint within the last 24 hours, but the request body was modified and doesn't match the original request.",
          name: "invalid_idempotent_request",
          statusCode: 409,
        },
        { status: 409 }
      );
    }
    sent.set(key, body);
    return Response.json({ id: "mail-1" });
  });
  return { ...list, sent };
};

void test("one inbox gets one confirmation a day whatever plus-tag it is asked under, and no answer says which was first", async () => {
  const list = resendWithKeys();
  const asks = async (email: string, time: number) =>
    await runWith(list.layer, signup({ email, website: "" }).pipe(at(time)));
  assert.equal(landing(await asks("A+one@Example.test", NOW)), "?status=sent");
  assert.deepEqual(
    [...list.sent.values()].map((body) => field(JSON.parse(body), "to")),
    [["a+one@example.test"]],
    "the mail goes to the address as typed"
  );
  assert.equal(landing(await asks("a+one@example.test", NOW)), "?status=sent");
  assert.equal(list.counted.length, 2);

  const tags = Array.from({ length: 50 }, (_, index) => `a+${index}`);
  const answers = await Promise.all(
    ["a", ...tags].map(async (name) =>
      landing(await asks(`${name}@example.test`, NOW))
    )
  );
  assert.deepEqual([...new Set(answers)], ["?status=sent"]);
  assert.equal(list.sent.size, 1, "51 more spellings of the address, no mail");
  assert.equal(list.counted.length, 2, "nothing sent, nothing counted");
  assert.equal(list.logs.length, 0, "no fault of ours or Resend's");

  assert.equal(landing(await asks("b@example.test", NOW)), "?status=sent");
  assert.equal(landing(await asks("a@elsewhere.test", NOW)), "?status=sent");
  assert.equal(landing(await asks("+a@example.test", NOW)), "?status=sent");
  assert.equal(landing(await asks("+b@example.test", NOW)), "?status=sent");
  assert.equal(
    landing(await asks("a+two@example.test", NOW + DAY)),
    "?status=sent"
  );
  assert.equal(list.sent.size, 6);
});

// What a visitor can see of the answer to one signup.
const answerTo = async (
  list: ReturnType<typeof resendWithKeys>,
  email: string,
  accept: string
) => {
  const [time, response] = await runWith(
    list.layer,
    signup({ email, website: "" }, { accept }).pipe(Effect.timed, at(NOW))
  );
  return {
    body: await response.text(),
    headers: [...response.headers],
    milliseconds: Duration.toMillis(time),
    status: response.status,
  };
};

void test("the answer to an inbox that has today's link is the answer to one that hasn't, and takes as long", async () => {
  for (const accept of ["application/json", "text/html"]) {
    const list = resendWithKeys();
    // oxlint-disable-next-line no-await-in-loop -- one address must be first
    const first = await answerTo(list, "a+one@example.test", accept);
    // oxlint-disable-next-line no-await-in-loop -- and the other second
    const second = await answerTo(list, "a+two@example.test", accept);
    assert.deepEqual(second, first);
    assert.equal(first.milliseconds, 1000);
    assert.equal(list.sent.size, 1);
  }
});

void test("a second press while the first mail is still being sent hears it was sent", async () => {
  const list = listOn(() =>
    Response.json(
      {
        message:
          "There is another request in progress with the same idempotency key.",
        name: "concurrent_idempotent_requests",
        statusCode: 409,
      },
      { status: 409 }
    )
  );
  const response = await runWith(list.layer, ask());
  assert.equal(landing(response), "?status=sent");
});

void test("the scheduled routes keep Vercel's settings: always run, and the daily one may take five minutes", () => {
  assert.equal(buyersRoute.dynamic, "force-dynamic");
  assert.equal(buyersRoute.maxDuration, 300);
  assert.equal(digestRoute.dynamic, "force-dynamic");
});

void test("without the list configured the scheduled routes answer 200 and call nothing", async () => {
  const list = listOn(undefined, {});
  const answers = await Promise.all(
    [daily(), monthly()].map(async (program) => {
      const response = await runWith(list.layer, program);
      const body: unknown = await response.json();
      return [response.status, body];
    })
  );
  const skipped = [200, { skipped: "the email list is not configured" }];
  assert.deepEqual(answers, [skipped, skipped]);
  assert.equal(list.calls.length, 0);
});

void test("the scheduled routes refuse a missing or wrong bearer token", async () => {
  const list = listOn();
  const refusals = await Promise.all(
    [undefined, "Bearer nope", "cron-secret", "bearer cron-secret"].flatMap(
      (authorization) =>
        [
          addOptedInBuyers(cron("/api/email/buyers", authorization)),
          digestDraft(cron("/api/email/digest", authorization)),
        ].map(async (program) => await runWith(list.layer, program))
    )
  );
  assert.deepEqual(
    refusals.map((response) => response.status),
    Array.from({ length: 8 }, () => 401)
  );
  assert.equal(list.calls.length, 0);
});

const isGithub = (request: Request) =>
  request.url.startsWith("https://api.github.com");

void test("the monthly route makes no draft for a month without releases", async () => {
  const list = listOn((request) =>
    isGithub(request) ? Response.json([]) : Response.json({ id: "x" })
  );
  const response = await runWith(list.layer, monthly().pipe(at(NOW)));
  assert.equal(response.status, 200);
  assert.deepEqual(await response.json(), { draft: null, month: "2026-11" });
  assert.equal(toResend(list.calls).length, 0);
});

const month = async (time: number) => {
  const list = listOn(() => Response.json([]));
  const response = await runWith(list.layer, monthly().pipe(at(time)));
  const body: unknown = await response.json();
  return field(body, "month");
};

void test("the monthly draft is for the calendar month before the run, on either side of a month's end", async () => {
  assert.equal(await month(Date.UTC(2026, 11, 31, 23, 59, 59, 999)), "2026-11");
  assert.equal(await month(Date.UTC(2027, 0, 1)), "2026-12");
  assert.equal(await month(Date.UTC(2027, 1, 28, 23, 59, 59, 999)), "2027-01");
  assert.equal(await month(Date.UTC(2027, 2, 1)), "2027-02");
});

void test("the monthly route turns last month's releases into one unsent draft", async () => {
  const slug = PRODUCT_SLUGS.find(
    (candidate) => readProductChangelog(candidate).length > 0
  );
  assert.ok(slug !== undefined);
  const [latest] = readProductChangelog(slug);
  assert.ok(latest !== undefined);
  const list = listOn((request) =>
    isGithub(request)
      ? Response.json([
          {
            draft: false,
            prerelease: false,
            published_at: "2026-11-15T10:00:00Z",
            tag_name: `${slug}/v${latest.version}`,
          },
        ])
      : Response.json(
          request.method === "GET"
            ? { data: [{ id: "launch", name: null }], object: "list" }
            : { id: "draft-9", object: "broadcast" }
        )
  );
  const response = await runWith(list.layer, monthly().pipe(at(NOW)));
  assert.equal(response.status, 200);
  assert.deepEqual(await response.json(), {
    draft: "draft-9",
    month: "2026-11",
  });
  const resend = toResend(list.calls);
  assert.deepEqual(asked(resend), ["GET /broadcasts", "POST /broadcasts"]);
  const body = await bodyOf(resend[1]);
  assert.deepEqual(Object.keys(isRecord(body) ? body : {}), [
    "from",
    "html",
    "name",
    "segment_id",
    "subject",
    "text",
  ]);
  assert.equal(field(body, "from"), ENV.EMAIL_FROM);
  assert.equal(field(body, "segment_id"), "segment-1");
  assert.ok(text(body, "html").includes(UNSUBSCRIBE));
  assert.ok(text(body, "text").includes(latest.version));
  await sendsNoBroadcast(list.calls);
});

// Last month's one release, and a Resend that keeps the broadcasts it is asked for. `create` answers the nth POST
// from the draft it would make: whether Resend keeps that draft, and what it says.
const draftKeeper = (
  create: (
    nth: number,
    made: Response
  ) => { readonly keeps: boolean; readonly says: Response }
) => {
  const slug = PRODUCT_SLUGS.find(
    (candidate) => readProductChangelog(candidate).length > 0
  );
  assert.ok(slug !== undefined);
  const [latest] = readProductChangelog(slug);
  assert.ok(latest !== undefined);
  const kept: { id: string; name: unknown; status: string }[] = [];
  let posts = 0;
  const list = listOn(async (request) => {
    if (isGithub(request)) {
      return Response.json([
        {
          published_at: "2026-11-15T10:00:00Z",
          tag_name: `${slug}/v${latest.version}`,
        },
      ]);
    }
    if (request.method === "GET") {
      return Response.json({ data: kept, has_more: false, object: "list" });
    }
    posts += 1;
    const id = `draft-${posts}`;
    const body: unknown = await request.clone().json();
    const { keeps, says } = create(posts, Response.json({ id }));
    if (keeps) {
      kept.push({ id, name: field(body, "name"), status: "draft" });
    }
    return says;
  });
  const run = async () => {
    const response = await runWith(list.layer, monthly().pipe(at(NOW)));
    return [response.status, field(await response.json(), "draft")];
  };
  return { calls: list.calls, kept, run };
};

void test("a second delivery of the monthly run finds the draft the first one made", async () => {
  const resend = draftKeeper((_, made) => ({ keeps: true, says: made }));
  assert.deepEqual(await resend.run(), [200, "draft-1"]);
  assert.deepEqual(await resend.run(), [200, "draft-1"]);
  assert.equal(resend.kept.length, 1);
  await sendsNoBroadcast(resend.calls);
});

void test("a monthly draft whose answer was lost is found, and is made only once", async () => {
  const resend = draftKeeper(() => ({
    keeps: true,
    says: new Response("upstream timed out", { status: 502 }),
  }));
  assert.deepEqual(await resend.run(), [200, "draft-1"]);
  assert.equal(resend.kept.length, 1);
});

void test("one failure at Resend doesn't cost the month its draft, and a refusal isn't asked again", async () => {
  const blip = draftKeeper((nth, made) =>
    nth === 1
      ? { keeps: false, says: new Response(null, { status: 503 }) }
      : { keeps: true, says: made }
  );
  assert.deepEqual(await blip.run(), [200, "draft-2"]);
  assert.equal(blip.kept.length, 1);

  const refused = draftKeeper(() => ({
    keeps: false,
    says: Response.json({ message: "Invalid from" }, { status: 422 }),
  }));
  assert.deepEqual(await refused.run(), [502, undefined]);
  assert.equal(
    asked(toResend(refused.calls)).filter((call) => call.startsWith("POST"))
      .length,
    1
  );
});

void test("the monthly route makes no draft when a release's note can't be read, or GitHub can't be", async () => {
  const githubs = [
    () =>
      Response.json([
        {
          published_at: "2026-11-15T10:00:00Z",
          tag_name: `${PRODUCT_SLUGS[0]}/v99.0.0`,
        },
      ]),
    () =>
      Response.json({ message: "API rate limit exceeded" }, { status: 403 }),
  ];
  const runs = await Promise.all(
    githubs.map(async (github) => {
      const list = listOn((request) =>
        isGithub(request) ? github() : Response.json({ id: "x" })
      );
      const response = await runWith(list.layer, monthly().pipe(at(NOW)));
      return {
        answer: [response.status, await response.json()],
        logged: list.logs.length,
        resend: toResend(list.calls).length,
      };
    })
  );
  for (const run of runs) {
    assert.deepEqual(run, {
      answer: [502, { error: "No draft made", month: "2026-11" }],
      logged: 1,
      resend: 0,
    });
  }
});

void test("the signup form mails a confirmation and adds no one", async () => {
  const list = listOn();
  const response = await runWith(
    list.layer,
    signup(
      { email: " New@Example.test ", website: "" },
      { host: "site.test", origin: "https://site.test" }
    )
  );
  assert.equal(response.status, 303);
  assert.equal(landing(response), "?status=sent");
  assert.deepEqual(asked(list.calls), ["POST /emails"]);
  assert.deepEqual(field(await bodyOf(list.calls[0]), "to"), [
    "new@example.test",
  ]);
});

void test("a request to join is counted by its plug-in and link source, which reach neither the mail nor the contact, and a subscriber is counted once", async () => {
  const free = PRODUCT_SLUGS.find((slug) => !PAID_SLUGS.includes(slug));
  assert.ok(free !== undefined);
  let listed = false;
  const list = listOn((request) => {
    const { pathname } = new URL(request.url);
    if (request.method === "POST" && pathname === "/contacts") {
      listed = true;
    }
    if (request.method === "GET" && pathname.endsWith("/segments")) {
      return Response.json({ data: [{ id: "segment-1" }] });
    }
    return request.method === "GET" && !listed
      ? notFound()
      : Response.json({ id: "a-id", unsubscribed: false });
  });

  const joining = await runWith(
    list.layer,
    signup({
      email: "a@example.test",
      product: free,
      source: "youtube",
      website: "",
    }).pipe(at(NOW))
  );
  assert.equal(landing(joining), "?status=sent");
  assert.deepEqual(list.counted, [
    ["signup", { product: free, source: "youtube" }],
  ]);
  const mail = await list.calls[0]?.request.clone().text();
  assert.ok(
    mail !== undefined && !mail.includes(free) && !mail.includes("youtube"),
    "the mail Resend keeps says nothing of where the signup came from"
  );
  const link = /https:\/\/site\.test\/email\/confirm\S+/u.exec(
    text(await bodyOf(list.calls[0]), "text")
  )?.[0];
  assert.ok(link !== undefined, "the mail carries the confirm link");
  const sent = new URL(link).searchParams;
  assert.deepEqual([...sent.keys()], ["token"]);
  const token = sent.get("token") ?? "";

  const confirmed = await runWith(list.layer, confirming(token).pipe(at(NOW)));
  assert.equal(landing(confirmed), "?status=confirmed");
  const created = list.calls.find(
    ({ request }) =>
      request.method === "POST" && request.url.endsWith("/contacts")
  );
  assert.deepEqual(await bodyOf(created), {
    email: "a@example.test",
    segments: [{ id: "segment-1" }],
    unsubscribed: false,
  });
  const again = await runWith(list.layer, confirming(token).pipe(at(NOW)));
  assert.equal(landing(again), "?status=confirmed");
  assert.deepEqual(
    list.counted,
    [
      ["signup", { product: free, source: "youtube" }],
      ["subscribed", {}],
    ],
    "a second press of Confirm adds no one and counts no one"
  );

  // A plug-in the site doesn't show or a source outside the scheme's shape is not counted.
  assert.deepEqual(signupTags("not-a-plugin", "You Tube&x=1"), {});
  assert.deepEqual(signupTags(undefined, "creator-ada"), {
    source: "creator-ada",
  });
});

void test("the signup form drops bots, refuses other sites and names a bad address", async () => {
  const list = listOn();
  const answers = await Promise.all(
    [
      signup({ email: "bot@example.test", website: "x" }),
      signup({ email: "bot@example.test" }),
      signup(
        { email: "a@example.test", website: "" },
        { host: "site.test", origin: "https://elsewhere.test" }
      ),
      signup(
        { email: "a@example.test", website: "" },
        { host: "site.test", origin: "null" }
      ),
      signup({ email: "nope", website: "" }),
      signup({ website: "" }),
    ].map(async (program) => await runWith(list.layer, program))
  );
  assert.deepEqual(
    answers.map((response) => [response.status, landing(response)]),
    [
      [303, "?status=sent"],
      [303, "?status=sent"],
      [403, null],
      [403, null],
      [303, "?status=address"],
      [303, "?status=address"],
    ]
  );
  assert.equal(list.calls.length, 0);
  assert.deepEqual(list.counted, [], "a bot is not counted");
});

void test("a signup body that isn't a form names the address, and asks Resend nothing", async () => {
  const list = listOn();
  const response = await runWith(
    list.layer,
    subscribe(
      new Request("https://site.test/api/email/subscribe", {
        body: JSON.stringify({ email: "a@example.test", website: "" }),
        headers: { "content-type": "application/json" },
        method: "POST",
      })
    )
  );
  assert.equal(landing(response), "?status=address");
  assert.equal(list.calls.length, 0);
});

void test("a failed confirmation mail says so instead of claiming it was sent", async () => {
  const list = listOn(() =>
    Response.json(
      { message: "nope", name: "validation_error" },
      { status: 422 }
    )
  );
  const response = await runWith(
    list.layer,
    signup({ email: "a@example.test", website: "" })
  );
  assert.equal(landing(response), "?status=failed");
  assert.deepEqual(list.counted, []);
});

void test("without the list configured the signup and confirm routes are not there", async () => {
  const list = listOn(undefined, {});
  const signed = await runWith(
    list.layer,
    signup({ email: "a@example.test", website: "" })
  );
  assert.equal(signed.status, 404);
  assert.equal(await signed.text(), "Not found");
  const confirmed = await runWith(list.layer, confirming("x"));
  assert.equal(confirmed.status, 404);
  assert.equal(list.calls.length, 0);
});

void test("only a valid token from the mail joins the list", async () => {
  const list = listOn((request) =>
    request.method === "GET" ? notFound() : Response.json({ id: "ok" })
  );
  const answer = async (program: ReturnType<typeof confirming>) =>
    landing(await runWith(list.layer, program.pipe(at(NOW))));
  assert.equal(
    await answer(
      confirming(signToken("a@example.test", SECRET, NOW - 9 * DAY))
    ),
    "?status=expired"
  );
  assert.equal(
    await answer(confirming(signToken("a@example.test", "t".repeat(32), NOW))),
    "?status=invalid"
  );
  assert.equal(
    await answer(confirm(post("/api/email/confirm", {}))),
    "?status=invalid"
  );
  assert.equal(
    await answer(
      confirm(
        new Request("https://site.test/api/email/confirm", {
          body: "{}",
          headers: { "content-type": "application/json" },
          method: "POST",
        })
      )
    ),
    "?status=invalid"
  );
  assert.equal(list.calls.length, 0);
  assert.equal(
    await answer(confirming(signToken("a@example.test", SECRET, NOW))),
    "?status=confirmed"
  );
  assert.deepEqual(asked(list.calls), [
    "GET /contacts/a%40example.test",
    "POST /contacts",
  ]);
});

const echo = (request: Request) =>
  Response.json(
    {
      message: `Invalid \`to\` field: a@example.test (${request.url})`,
      name: "validation_error",
    },
    { status: 422 }
  );

const noAddressIn = (logs: readonly { text: string }[]) => {
  for (const { text: line } of logs) {
    assert.doesNotMatch(line, /a(?:@|%40)example/iu, line);
  }
};

void test("no address reaches a log line when Resend refuses, can't be reached or answers what it shouldn't", async () => {
  // A mail's answer isn't read, so an odd 2xx still sends it; the contact read decodes its answer.
  const resends: [string, Parameters<typeof fakeFetch>[0], string][] = [
    ["refused", echo, "?status=failed"],
    [
      "undecodable",
      () => Response.json({ email: "a@example.test", object: "contact" }),
      "?status=sent",
    ],
    [
      "not JSON",
      () => new Response("<html>a@example.test</html>"),
      "?status=sent",
    ],
    [
      "unreachable",
      () => {
        throw new TypeError("fetch failed for a@example.test");
      },
      "?status=failed",
    ],
  ];
  const token = signToken("a@example.test", SECRET, NOW);
  const runs = await Promise.all(
    resends.map(async ([name, answer, mailed]) => {
      const list = listOn(answer);
      const answers = await runWith(
        list.layer,
        Effect.all([
          subscribe(
            post("/api/email/subscribe", {
              email: "a@example.test",
              website: "",
            })
          ),
          confirming(token),
        ]).pipe(after("30 seconds"), at(NOW))
      );
      return { landed: answers.map(landing), list, mailed, name };
    })
  );
  for (const { landed, list, mailed, name } of runs) {
    assert.deepEqual(landed, [mailed, "?status=failed"], name);
    assert.equal(list.logs.length, mailed === "?status=sent" ? 1 : 2, name);
    noAddressIn(list.logs);
  }
  const buyers = listOn((request) =>
    isPolar(request) ? orderPage([polarOrder("a@example.test")]) : echo(request)
  );
  const response = await runWith(buyers.layer, daily());
  assert.deepEqual(await response.json(), { listed: 0, failed: 1 });
  assert.equal(buyers.logs.length, 1);
  noAddressIn(buyers.logs);
  // An order Polar answers in a shape the site doesn't read, a buyer's address in it.
  const odd = listOn(() =>
    orderPage([
      polarOrder("a@example.test", {
        customer: { created_at: 7, email: "a@example.test" },
      }),
    ])
  );
  const unread = await runWith(odd.layer, daily());
  assert.equal(unread.status, 502);
  assert.equal(odd.logs.length, 1);
  noAddressIn(odd.logs);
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

const jsonSignup = (
  fields: Record<string, string>,
  headers: Record<string, string> = {}
) =>
  signup(fields, {
    accept: "application/json",
    host: "site.test",
    origin: "https://site.test",
    ...headers,
  });

void test("enhanced clients accepting JSON get typed replies with no-store caching and distinct empty/format errors", async () => {
  const ok = listOn();
  const sent = await runWith(
    ok.layer,
    jsonSignup({ email: "  New@Example.TEST ", source: "youtube", website: "" })
  );
  assert.equal(sent.status, 200);
  assert.equal(sent.headers.get("cache-control"), "no-store");
  assert.deepEqual(await sent.json(), { status: "sent" });
  assert.deepEqual(ok.counted, [["signup", { source: "youtube" }]]);

  const empty = await runWith(
    ok.layer,
    jsonSignup({ email: "   ", website: "" })
  );
  assert.equal(empty.status, 422);
  assert.equal(empty.headers.get("cache-control"), "no-store");
  assert.deepEqual(await empty.json(), {
    issue: "empty",
    message: "Enter your email address.",
    status: "address",
  });

  const missingAt = await runWith(
    ok.layer,
    jsonSignup({ email: "nope", website: "" })
  );
  assert.equal(missingAt.status, 422);
  assert.deepEqual(await missingAt.json(), {
    issue: "missing-at",
    message: "Add an @ and domain name.",
    status: "address",
  });

  const bot = await runWith(
    ok.layer,
    jsonSignup({ email: "bot@example.test", website: "http://spam.test" })
  );
  assert.equal(bot.status, 200);
  assert.deepEqual(await bot.json(), { status: "sent" });
  assert.equal(ok.calls.length, 1, "only the genuine signup called Resend");

  const failing = listOn(() =>
    Response.json({ message: "down" }, { status: 500 })
  );
  const failed = await runWith(
    failing.layer,
    jsonSignup({ email: "a@example.test", website: "" }).pipe(
      after("30 seconds")
    )
  );
  assert.equal(failed.status, 502);
  assert.equal(failed.headers.get("cache-control"), "no-store");
  assert.deepEqual(await failed.json(), {
    message: "Couldn’t send right now. Try again.",
    status: "failed",
  });

  const off = listOn(undefined, {});
  const unavailable = await runWith(
    off.layer,
    jsonSignup({ email: "a@example.test", website: "" })
  );
  assert.equal(unavailable.status, 404);
  assert.deepEqual(await unavailable.json(), {
    message: "Not found",
    status: "failed",
  });
});

void test("Schema.fromFormData rejects duplicated keys and file fields, and origin checks honor forwarded hosts and Sec-Fetch-Site", async () => {
  const list = listOn();

  // Duplicate honeypot field (website=&website=spam) is treated as a bot.
  const dupBot = new FormData();
  dupBot.append("email", "bot@example.test");
  dupBot.append("website", "");
  dupBot.append("website", "spam");
  const botResponse = await runWith(
    list.layer,
    subscribe(
      new Request("https://site.test/api/email/subscribe", {
        body: dupBot,
        headers: { accept: "application/json" },
        method: "POST",
      })
    )
  );
  assert.equal(botResponse.status, 200);
  assert.deepEqual(await botResponse.json(), { status: "sent" });

  // Duplicate email field or a File value is refused without calling Resend.
  const dupEmail = new FormData();
  dupEmail.append("email", "a@example.test");
  dupEmail.append("email", "b@example.test");
  dupEmail.append("website", "");
  const dupResponse = await runWith(
    list.layer,
    subscribe(
      new Request("https://site.test/api/email/subscribe", {
        body: dupEmail,
        headers: { accept: "application/json" },
        method: "POST",
      })
    )
  );
  assert.equal(dupResponse.status, 422);

  // Sec-Fetch-Site: cross-site is refused even without an Origin header.
  const crossSite = await runWith(
    list.layer,
    signup(
      { email: "a@example.test", website: "" },
      { "sec-fetch-site": "cross-site" }
    )
  );
  assert.equal(crossSite.status, 403);
  assert.equal(list.calls.length, 0);

  // Comma-separated X-Forwarded-Host matches its first host against Origin.
  const proxied = await runWith(
    list.layer,
    jsonSignup(
      { email: "a@example.test", website: "" },
      {
        host: "internal.local",
        origin: "https://site.test",
        "x-forwarded-host": "site.test, edge.internal",
      }
    )
  );
  assert.equal(proxied.status, 200);
  assert.equal(list.calls.length, 1);
});
