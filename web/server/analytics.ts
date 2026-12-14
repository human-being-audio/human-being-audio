import { track } from "@vercel/analytics/server";
import { Context, Effect, Layer, Schema } from "effect";

import type {
  AnalyticsEvent,
  AnalyticsProperties,
  EventArguments,
} from "../lib/analytics-events.ts";
import type { SignupTags } from "../lib/email-list.ts";

class AnalyticsError extends Schema.TaggedError<
  AnalyticsError,
  { readonly brand: unique symbol }
>()("AnalyticsError", { cause: Schema.Defect(), event: Schema.String }) {}

export class Analytics extends Context.Service<
  Analytics,
  {
    // Never fails: a count that doesn't reach Vercel is logged, and the caller goes on.
    readonly count: <Event extends AnalyticsEvent>(
      event: Event,
      ...properties: EventArguments<Event>
    ) => Effect.Effect<void>;
  }
>()("web/server/Analytics") {}

export const analyticsWith = (send: typeof track) =>
  Layer.succeed(
    Analytics,
    Analytics.of({
      count: Effect.fn("Analytics.count")(
        function* (event: AnalyticsEvent, properties?: AnalyticsProperties) {
          yield* Effect.tryPromise({
            catch: (cause) => new AnalyticsError({ cause, event }),
            try: () => send(event, { ...properties }),
          });
        },
        Effect.catchTag("AnalyticsError", ({ cause, event }) =>
          Effect.logError(`Not counted: ${event}`, cause)
        )
      ),
    })
  );

export const AnalyticsLive = analyticsWith(track);

// The list's two counts, neither with the address: "signup" when someone asks to join, by the
// plug-in page and link source the form sent, and "subscribed" when a Confirm puts them on the list.
export const countSignup = Effect.fn("countSignup")(function* (
  event: "signup" | "subscribed",
  tags: SignupTags = {}
) {
  const analytics = yield* Analytics;
  yield* analytics.count(event, { ...tags });
});
