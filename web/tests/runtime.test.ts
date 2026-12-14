import assert from "node:assert/strict";
import { test } from "node:test";

import { Effect, Layer } from "effect";

import { AppLayer, route, run } from "../server/runtime.ts";
import { environment } from "./effect.ts";

const noop = (): void => {
  // Silence for console mocks.
};

void test("the app's services start with no environment at all", async () => {
  await Effect.runPromise(
    Layer.build(AppLayer).pipe(Effect.scoped, Effect.provide(environment({})))
  );
});

void test("run gives a page the program's value", async () => {
  assert.equal(await run(Effect.succeed(42)), 42);
});

// run's type takes no program that can still fail, so the only throw a page sees is one it chose.
void test("run throws for a page whose program chose to die", async () => {
  await assert.rejects(
    run(Effect.die(new Error("keep the last good page"))),
    /keep the last good page/u
  );
});

void test("a route answers with its program's Response", async () => {
  const handler = route("test.ok", (request: Request) =>
    Effect.succeed(new Response(new URL(request.url).pathname))
  );
  const response = await handler(new Request("https://example.test/hello"));
  assert.equal(await response.text(), "/hello");
});

void test("a route whose program dies answers 500 and logs the defect once", async (t) => {
  const log = t.mock.method(console, "log", noop);
  const error = t.mock.method(console, "error", noop);
  const handler = route("test.dies", () => Effect.die(new Error("boom")));
  const response = await handler();
  assert.equal(response.status, 500);
  const lines = [...log.mock.calls, ...error.mock.calls].map(
    ({ arguments: args }) => args.map(String).join(" ")
  );
  assert.equal(
    lines.filter((line) => line.includes("test.dies failed")).length,
    1,
    lines.join("\n")
  );
  assert.ok(lines.some((line) => line.includes("boom")));
});

void test("a route that is interrupted answers 503", async (t) => {
  t.mock.method(console, "log", noop);
  t.mock.method(console, "error", noop);
  const response = await route("test.interrupted", () => Effect.interrupt)();
  assert.equal(response.status, 503);
});
