import assert from "node:assert/strict";
import { test } from "node:test";

import { Effect, Layer, Stream, Tracer } from "effect";
import { FetchHttpClient } from "effect/http";

import { Analytics, analyticsWith } from "../server/analytics.ts";
import { Github, GithubLive } from "../server/github.ts";
import { Polar, PolarLive } from "../server/polar.ts";
import { Resend, ResendLive } from "../server/resend.ts";
import { environment, fakeFetch, runWith } from "./effect.ts";

// Each vendor's failures are tagged errors.
interface VendorError {
  readonly _tag: string;
}

// Every member of a vendor service: a call of it with the span that call opens, or null for a
// member that asks the vendor nothing. A member added to a service fails to compile until it is
// listed here.
type Calls<Service> = {
  readonly [Member in keyof Service]:
    | null
    | readonly [
        span: string,
        call: (service: Service) => Effect.Effect<unknown, VendorError>,
      ];
};

const MAIL = { html: "<p>Hello</p>", subject: "Hello", text: "Hello" };

const ANALYTICS: Calls<(typeof Analytics)["Service"]> = {
  count: ["Analytics.count", (analytics) => analytics.count("subscribed")],
};

// A call that reads a page at a time opens its span a page.
const GITHUB: Calls<(typeof Github)["Service"]> = {
  openIssues: [
    "Github.issuePage",
    (github) => Stream.runDrain(github.openIssues("known issue")),
  ],
  publishedReleases: [
    "Github.releasePage",
    (github) => Stream.runDrain(github.publishedReleases),
  ],
  release: ["Github.release", (github) => github.release("datum/v1.0.0")],
  releaseFile: [
    "Github.releaseFile",
    (github) => github.releaseFile("https://files.example.test/release.json"),
  ],
  releases: [
    "Github.releasePage",
    (github) => Stream.runDrain(github.releases),
  ],
};

const POLAR: Calls<(typeof Polar)["Service"]> = {
  checkout: ["Polar.checkout", (polar) => polar.checkout("c1")],
  createCheckout: [
    "Polar.createCheckout",
    (polar) =>
      polar.createCheckout({
        metadata: { item: "bundle" },
        products: ["p1"],
        return_url: "https://example.test/",
        success_url: "https://example.test/thanks",
      }),
  ],
  customerOrders: [
    "Polar.customerOrders",
    (polar) => polar.customerOrders("customer-1"),
  ],
  customerSession: [
    "Polar.customerSession",
    (polar) => polar.customerSession("customer-1"),
  ],
  orders: ["Polar.orderPage", (polar) => Stream.runDrain(polar.orders({}))],
  products: ["Polar.products", (polar) => polar.products(["p1"])],
  store: null,
};

const RESEND: Calls<(typeof Resend)["Service"]> = {
  createDraft: ["Resend.createDraft", (resend) => resend.createDraft(MAIL)],
  sendEmail: [
    "Resend.sendEmail",
    (resend) => resend.sendEmail("someone@example.test", MAIL, "key-1"),
  ],
  upsertContact: [
    "Resend.upsertContact",
    (resend) =>
      resend.upsertContact("someone@example.test", { resubscribe: false }),
  ],
};

const callsOf = <Service>(calls: Calls<Service>) =>
  Object.values<Calls<Service>[keyof Service]>(calls).filter(
    (entry) => entry !== null
  );

const spansOf = <Service>(calls: Calls<Service>) =>
  callsOf(calls).map(([span]) => span);

// Makes every call, whatever each answers: only the spans they open are read.
const make = <Service>(service: Service, calls: Calls<Service>) =>
  Effect.forEach(callsOf(calls), ([, call]) => Effect.exit(call(service)), {
    discard: true,
  });

void test("every call a vendor service makes opens a span named for the service and the call", async () => {
  const opened = new Set<string>();
  const tracer = Tracer.make({
    span: (options) => {
      opened.add(options.name);
      return Tracer.nativeTracer.span(options);
    },
  });
  const layer = Layer.mergeAll(
    GithubLive,
    PolarLive,
    ResendLive,
    analyticsWith(async () => {
      await Promise.resolve();
    })
  ).pipe(
    Layer.provideMerge(
      Layer.mergeAll(
        FetchHttpClient.layer,
        fakeFetch(() => Response.json({})).layer,
        // Everything the email list needs: short of one, Resend is asked nothing.
        environment({
          CRON_SECRET: "cron-secret",
          EMAIL_FROM: "Human Being Audio <news@example.test>",
          EMAIL_POSTAL_ADDRESS: "1 Test Street, Testville",
          EMAIL_SIGNING_SECRET: "s".repeat(32),
          POLAR_ACCESS_TOKEN: "polar-test",
          RESEND_API_KEY: "re_test",
          RESEND_SEGMENT_ID: "segment-1",
        })
      )
    )
  );
  await runWith(
    layer,
    Effect.gen(function* () {
      yield* make(yield* Analytics, ANALYTICS);
      yield* make(yield* Github, GITHUB);
      yield* make(yield* Polar, POLAR);
      yield* make(yield* Resend, RESEND);
    }).pipe(Effect.withTracer(tracer))
  );
  const expected = [
    ...spansOf(ANALYTICS),
    ...spansOf(GITHUB),
    ...spansOf(POLAR),
    ...spansOf(RESEND),
  ];
  assert.equal(expected.length, 15);
  for (const span of expected) {
    assert.ok(
      opened.has(span),
      `No span named ${span} was opened. Write the call as Effect.fn("${span}")(function* …) in its service, as server/resend.ts does, so a trace and a log line name the vendor call.`
    );
  }
});
