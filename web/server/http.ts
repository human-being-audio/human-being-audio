import type { Duration, Redacted } from "effect";
import { Effect, flow, Schedule } from "effect";
import {
  FetchHttpClient,
  HttpClient,
  HttpClientError,
  HttpClientRequest,
} from "effect/http";

// How the site talks to a vendor's JSON API. Each vendor service makes its client here once and
// decodes every body it reads with a Schema (HttpClientResponse.schemaBodyJson).
export interface Vendor {
  readonly baseUrl: string;
  readonly headers: Readonly<Record<string, string>>;
  readonly token: Redacted.Redacted | undefined;
  // The whole read, its retries and its body included: a page never waits longer for a vendor.
  readonly timeout: Duration.Input;
  readonly retries: number;
  // A vendor that asks for a longer wait than this (Retry-After) gets its failure answered now.
  readonly longestWait: Duration.Input;
  // The wait before each retry when the vendor names none. Unset: 200 ms, doubling.
  readonly spacing?: Duration.Input;
  // The requests a retry may send again after any transient failure. The others go again only
  // after a 429, which says the vendor did nothing with them. Unset: every request.
  readonly safeToRepeat?: (
    request: HttpClientRequest.HttpClientRequest
  ) => boolean;
}

const pace = (
  spacing: Duration.Input | undefined
): Schedule.Schedule<unknown> =>
  spacing === undefined
    ? Schedule.exponential("200 millis")
    : Schedule.spaced(spacing);

const retrySchedule = ({ longestWait, safeToRepeat, spacing }: Vendor) => {
  const paced = pace(spacing).pipe(
    Schedule.while(HttpClient.retryAfterAtMost(longestWait))
  );
  return safeToRepeat === undefined
    ? paced
    : paced.pipe(
        Schedule.while(
          // A failure that names no request is one this can't judge, so it is not repeated.
          ({ input }) =>
            HttpClientError.isHttpClientError(input) &&
            (safeToRepeat(input.request) || input.response?.status === 429)
        )
      );
};

export const vendorClient =
  (vendor: Vendor) =>
  (client: HttpClient.HttpClient): HttpClient.HttpClient =>
    client.pipe(
      HttpClient.mapRequest(
        flow(
          HttpClientRequest.prependUrl(vendor.baseUrl),
          HttpClientRequest.setHeaders(vendor.headers),
          vendor.token === undefined
            ? (request) => request
            : HttpClientRequest.bearerToken(vendor.token),
          HttpClientRequest.acceptJson
        )
      ),
      // Every body, a refusal's too, is read inside the timeout, so a body that stalls is a
      // timed-out read, as fetch's own AbortSignal.timeout made it, and a refusal's reason can be
      // logged. The response keeps the bytes, or the failure to read them, for whoever reads next.
      HttpClient.tap((response) => Effect.ignore(response.arrayBuffer)),
      HttpClient.filterStatusOk,
      HttpClient.tap((response) => response.arrayBuffer),
      HttpClient.retryTransient({
        schedule: retrySchedule(vendor),
        times: vendor.retries,
      }),
      HttpClient.timeout(vendor.timeout),
      // Trace headers carry a new span id each request, and Next's data cache keys a fetch on its
      // headers: with them, no read would ever be answered from the cache.
      HttpClient.transform((send) =>
        Effect.provideService(send, HttpClient.TracerPropagationEnabled, false)
      )
    );

// Next's `next: { revalidate }` fetch option for one request: its data cache keeps the answer this
// many seconds.
export const revalidate =
  (seconds: number) =>
  <A, E, R>(effect: Effect.Effect<A, E, R>): Effect.Effect<A, E, R> =>
    Effect.provideService(effect, FetchHttpClient.RequestInit, {
      next: { revalidate: seconds },
    });
