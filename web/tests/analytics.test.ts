import assert from "node:assert/strict";
import { readdirSync, readFileSync } from "node:fs";
import { test } from "node:test";

import { Effect, Layer } from "effect";

import {
  ANALYTICS_EVENTS,
  CLICK_EVENTS,
  clickEvents,
} from "../lib/analytics-events.ts";
import { Analytics, analyticsWith, countSignup } from "../server/analytics.ts";
import { capturedLogs, runWith } from "./effect.ts";

interface Sent {
  readonly event: string;
  readonly properties: unknown;
}

const counting = (fail = false) => {
  const sent: Sent[] = [];
  const logs = capturedLogs();
  const layer = Layer.merge(
    analyticsWith(async (event, properties) => {
      sent.push({ event, properties });
      if (fail) {
        throw new Error("Vercel is down");
      }
      await Promise.resolve();
    }),
    logs.layer
  );
  return { layer, logs: logs.logs, sent };
};

void test("countSignup counts the event with the form's plug-in and source, and nothing else", async () => {
  const { layer, sent } = counting();
  await runWith(
    layer,
    Effect.all([
      countSignup("signup", { product: "pole-field", source: "youtube" }),
      countSignup("subscribed"),
    ])
  );
  assert.deepEqual(sent, [
    {
      event: "signup",
      properties: { product: "pole-field", source: "youtube" },
    },
    { event: "subscribed", properties: {} },
  ]);
});

void test("a count that can't reach Vercel never fails its caller, and is logged once", async () => {
  const { layer, logs, sent } = counting(true);
  await runWith(
    layer,
    Effect.gen(function* () {
      yield* countSignup("signup");
      const analytics = yield* Analytics;
      yield* analytics.count("checkout_started", { product: "bundle" });
    })
  );
  assert.equal(sent.length, 2);
  assert.deepEqual(
    logs.map(({ level }) => level),
    ["Error", "Error"]
  );
  assert.match(logs[0]?.text ?? "", /signup[\s\S]*Vercel is down/u);
});

// The type checker is the test of these counts: they are compiled, never run.
const typedCounts = (analytics: Analytics["Service"]) => [
  // @ts-expect-error checkout_started carries its product
  analytics.count("checkout_started"),
  // @ts-expect-error a download carries its platform as well as its product
  analytics.count("download", { product: "kick-stencil" }),
  analytics.count("checkout_started", { product: "bundle" }),
  analytics.count("download", { os: "macos", product: "kick-stencil" }),
  analytics.count("signup"),
  analytics.count("subscribed"),
];

void test("a count leaves out properties only where its event's catalogue entry requires none", () => {
  assert.equal(typeof typedCounts, "function");
});

const EVENT_NAMES =
  /data-track="(?<link>[\w-]+)"|<TrackOnce name="(?<once>[\w-]+)"|(?:track|countSignup|count)\(\s*"(?<call>[\w-]+)"/gu;

void test("every event the site counts is on the list in lib/analytics-events.ts, and every listed one is counted", () => {
  const web = new URL("..", import.meta.url);
  const sent = new Set<string>();
  for (const folder of ["app", "server"]) {
    for (const file of readdirSync(new URL(folder, web), {
      encoding: "utf-8",
      recursive: true,
    })) {
      if (!/\.tsx?$/u.test(file)) {
        continue;
      }
      const text = readFileSync(new URL(`${folder}/${file}`, web), "utf-8");
      for (const { groups } of text.matchAll(EVENT_NAMES)) {
        const name = groups?.link ?? groups?.once ?? groups?.call;
        if (name !== undefined) {
          sent.add(name);
        }
      }
    }
  }
  // What app/track-clicks.tsx sends for a press of each kind of link, from a tagged visit.
  for (const track of CLICK_EVENTS) {
    for (const [name] of clickEvents(
      { os: "macos", product: "pole-field", track },
      "youtube"
    )) {
      sent.add(name);
    }
  }
  const listed: ReadonlySet<string> = new Set(ANALYTICS_EVENTS);
  assert.deepEqual(
    [...sent].filter((name) => !listed.has(name)),
    [],
    "add the event to ANALYTICS_EVENTS in lib/analytics-events.ts, or it starts a count no report reads"
  );
  assert.deepEqual(
    ANALYTICS_EVENTS.filter((name) => !sent.has(name)),
    [],
    "nothing counts this event any more: take it off ANALYTICS_EVENTS"
  );
});

void test("a download from a tagged visit is counted again as download_source, to carry where the visit came from", () => {
  const link = { os: "windows", product: "kick-stencil", track: "download" };
  assert.deepEqual(clickEvents(link, "youtube"), [
    ["download", { os: "windows", product: "kick-stencil" }],
    ["download_source", { product: "kick-stencil", source: "youtube" }],
  ]);
  assert.deepEqual(clickEvents(link, undefined), [
    ["download", { os: "windows", product: "kick-stencil" }],
  ]);
});

void test("a Buy press carries its product, and the visit's source in the same event", () => {
  const link = { product: "bundle", track: "buy" };
  assert.deepEqual(clickEvents(link, "kvr"), [
    ["buy", { product: "bundle", source: "kvr" }],
  ]);
  assert.deepEqual(clickEvents(link, undefined), [
    ["buy", { product: "bundle" }],
  ]);
});

void test("a data-track value that is not a click event in the catalogue, or a link missing what its event carries, sends nothing", () => {
  for (const track of CLICK_EVENTS) {
    assert.equal(
      clickEvents(
        { os: "macos", product: "kick-stencil", track },
        undefined
      )[0]?.[0],
      track,
      "clickEvents in lib/analytics-events.ts drops this click event: say what a press of its link sends"
    );
  }
  for (const track of [
    undefined,
    "",
    "Buy",
    "purchase",
    "download_source",
    "checkout_started",
    "toString",
  ]) {
    assert.deepEqual(
      clickEvents({ os: "macos", product: "kick-stencil", track }, "youtube"),
      [],
      String(track)
    );
  }
  assert.deepEqual(
    clickEvents({ os: "macos", track: "download" }, undefined),
    []
  );
  assert.deepEqual(clickEvents({ product: "", track: "buy" }, undefined), []);
  assert.deepEqual(
    clickEvents(
      { os: "", product: "kick-stencil", track: "download" },
      undefined
    ),
    []
  );
});
