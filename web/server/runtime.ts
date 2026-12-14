import { Cause, Effect, Exit, Layer, Logger, ManagedRuntime } from "effect";
import { FetchHttpClient } from "effect/http";

import { AnalyticsLive } from "./analytics.ts";
import { siteConfig } from "./config.ts";
import { GithubLive } from "./github.ts";
import { PolarLive } from "./polar.ts";
import { ResendLive } from "./resend.ts";

// A JSON line a log entry in production, at its level, for the deployment's log; readable lines
// everywhere else.
const LoggerLive = Layer.unwrap(
  siteConfig.pipe(
    Effect.map(({ production }) =>
      Logger.layer([
        production
          ? Logger.withLeveledConsole(Logger.formatJson)
          : Logger.consolePretty(),
      ])
    )
  )
);

// Every service a server program can use. Building it never fails: what it reads from the
// environment has a meaning for every value (config.ts).
export const AppLayer = Layer.mergeAll(
  GithubLive,
  AnalyticsLive,
  PolarLive,
  ResendLive
).pipe(Layer.provide(FetchHttpClient.layer), Layer.provideMerge(LoggerLive));

export type AppServices = Layer.Success<typeof AppLayer>;

const runtime = ManagedRuntime.make(AppLayer);

// For a server component: `await run(program)`. The program has already answered every failure it
// expects with a value the page can show, so a page never throws by accident; one that must throw
// (so ISR keeps the last good page) says so with Effect.orDie.
export const run = async <A>(
  effect: Effect.Effect<A, never, AppServices>
): Promise<A> => await runtime.runPromise(effect);

// A route handler: `export const GET = route("name", (request) => program)`. The program answers
// every failure it expects with a Response of its own. What is left is logged once and answered
// 500 for a defect, 503 for anything else: an interruption, or services that could not start.
export const route =
  <Args extends readonly unknown[]>(
    name: string,
    handler: (...args: Args) => Effect.Effect<Response, never, AppServices>
  ) =>
  async (...args: Args): Promise<Response> => {
    const exit = await runtime.runPromiseExit(
      Effect.suspend(() => handler(...args)).pipe(Effect.withSpan(name))
    );
    if (Exit.isSuccess(exit)) {
      return exit.value;
    }
    await Effect.runPromise(
      Effect.logError(`${name} failed`, exit.cause).pipe(
        Effect.provide(LoggerLive)
      )
    );
    return new Response(null, {
      status: Cause.hasDies(exit.cause) ? 500 : 503,
    });
  };
