import { Cause, ConfigProvider, Effect, Fiber, Layer, Logger } from "effect";
import type { Duration } from "effect";
import { FetchHttpClient } from "effect/http";
import { TestClock } from "effect/testing";

// Runs a program with these layers, on the test clock: time moves only when the test moves it.
export const runWith = async <A, E, R, LE>(
  layer: Layer.Layer<R, LE>,
  effect: Effect.Effect<A, E, R>
): Promise<A> =>
  await Effect.runPromise(
    effect.pipe(Effect.provide(Layer.merge(layer, TestClock.layer())))
  );

// Runs a program that waits (a retry's sleep, a timeout) with the test clock moved on by `time`.
export const after =
  (time: Duration.Input) =>
  <A, E, R>(effect: Effect.Effect<A, E, R>): Effect.Effect<A, E, R> =>
    Effect.gen(function* () {
      const fiber = yield* Effect.forkChild(effect);
      yield* TestClock.adjust(time);
      return yield* Fiber.join(fiber);
    });

// An environment of these variables only, read as the server reads process.env (an empty one is
// unset).
export const environment = (variables: Record<string, string>) =>
  ConfigProvider.layer(ConfigProvider.fromEnv({ env: variables }));

export interface FetchCall {
  readonly request: Request;
  readonly init: RequestInit;
}

// fetch, answered by `answer` and recorded: no request leaves the test and no global changes.
export const fakeFetch = (
  answer: (request: Request, call: number) => Response | Promise<Response>
) => {
  const calls: FetchCall[] = [];
  const layer = Layer.succeed(
    FetchHttpClient.Fetch,
    async (input: string | URL | Request, init?: RequestInit) => {
      const request = new Request(input, init);
      calls.push({ init: init ?? {}, request });
      return await answer(request, calls.length);
    }
  );
  return { calls, layer };
};

export interface Logged {
  readonly level: string;
  readonly text: string;
}

// The logs a program writes, each as its level and its message and cause in one string.
export const capturedLogs = () => {
  const logs: Logged[] = [];
  const layer = Logger.layer([
    Logger.make(({ cause, logLevel, message }) => {
      const parts = Array.isArray(message) ? message : [message];
      logs.push({
        level: logLevel,
        text: [...parts.map(String), Cause.pretty(cause)].join(" "),
      });
    }),
  ]);
  return { layer, logs };
};
