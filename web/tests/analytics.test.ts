import assert from "node:assert/strict";
import { readdirSync, readFileSync } from "node:fs";
import { test } from "node:test";

import { Effect, Layer } from "effect";

import { ANALYTICS_EVENTS } from "../lib/analytics-events.ts";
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
  // A tagged visit's download is counted again as "<event>_source" (app/track-clicks.tsx).
  sent.add("download_source");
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
