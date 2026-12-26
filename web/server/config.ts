import { Config, Effect, Option, Redacted, Schema } from "effect";

import { SIGNING_SECRET_MIN } from "../lib/email-list.ts";

// Every environment variable the server reads, each declared here once. None of them fails: an
// unset, empty or malformed variable keeps the meaning the site has always given it, so a layer
// that reads one never fails to build and takes every page with it.

const POLAR_ACCESS_TOKEN = Config.option(Config.Redacted("POLAR_ACCESS_TOKEN"));

// The email list's variables count when they hold more than spaces, and are read trimmed.
const trimmed = (name: string) =>
  Config.option(Config.String(name)).pipe(
    Config.map(Option.map((text) => text.trim())),
    Config.map(Option.filter((text) => text.length > 0))
  );

const noProducts: Readonly<Record<string, string>> = {};

// POLAR_PRODUCT_IDS maps each store key (a paid slug or "edition-<year>") to its Polar product id,
// per Vercel environment. A map that isn't one sells nothing, and says so in the log.
const POLAR_PRODUCT_IDS = Config.schema(
  Schema.fromJsonString(Schema.Record(Schema.String, Schema.String)),
  "POLAR_PRODUCT_IDS"
).pipe(
  Config.withDefault(noProducts),
  Effect.catch(({ message }) =>
    Effect.logError(
      "POLAR_PRODUCT_IDS is not a JSON map of store keys to Polar product ids, so the store is off",
      message
    ).pipe(Effect.as(noProducts))
  )
);

// The store. Without a token nothing is for sale; any POLAR_SERVER but "production" is the
// sandbox.
export const polarConfig = Effect.all({
  productIds: POLAR_PRODUCT_IDS,
  server: Config.String("POLAR_SERVER").pipe(
    Config.map((server) =>
      server === "production" ? "production" : "sandbox"
    ),
    Config.withDefault("sandbox")
  ),
  token: POLAR_ACCESS_TOKEN,
});

// The email list's one gate: None until every variable it needs is set, and the signing secret is
// long enough. Then no form shows and the scheduled routes do nothing.
export const emailListConfig = Config.all({
  apiKey: trimmed("RESEND_API_KEY"),
  cronSecret: trimmed("CRON_SECRET"),
  from: trimmed("EMAIL_FROM"),
  polarToken: POLAR_ACCESS_TOKEN.pipe(
    Config.map(
      Option.filter((token) => Redacted.value(token).trim().length > 0)
    )
  ),
  segmentId: trimmed("RESEND_SEGMENT_ID"),
  signingSecret: trimmed("EMAIL_SIGNING_SECRET"),
}).pipe(
  Config.map((variables) =>
    Option.all(variables).pipe(
      Option.filter(
        ({ signingSecret }) => signingSecret.length >= SIGNING_SECRET_MIN
      ),
      Option.map(({ apiKey, cronSecret, from, segmentId, signingSecret }) => ({
        apiKey: Redacted.make(apiKey),
        cronSecret: Redacted.make(cronSecret),
        from,
        segmentId,
        signingSecret: Redacted.make(signingSecret),
      }))
    )
  )
);

// GitHub's API, for the releases and the known issues. Without a token the reads are anonymous,
// and rate limited by address.
export const githubConfig = Effect.all({
  manifests: Config.option(
    Config.schema(
      Schema.fromJsonString(Schema.Record(Schema.String, Schema.String)),
      "STUDIO_CI_MANIFESTS"
    )
  ).pipe(Effect.orDie),
  token: Config.option(Config.Redacted("STUDIO_RELEASES_TOKEN")),
});

export const siteConfig = Config.all({
  // Next.js sets NEXT_PHASE=phase-production-build during `next build`.
  building: Config.String("NEXT_PHASE").pipe(
    Config.map((value) => value === "phase-production-build"),
    Config.withDefault(false)
  ),
  // Vercel sets VERCEL=1 on its builds and functions: the analytics script loads only there.
  onVercel: Config.String("VERCEL").pipe(
    Config.map((value) => value === "1"),
    Config.withDefault(false)
  ),
  production: Config.String("NODE_ENV").pipe(
    Config.map((value) => value === "production"),
    Config.withDefault(false)
  ),
});

// Whether this is a Vercel deployment, for the layout. Reading it can't fail; if it ever did, the
// analytics script would stay off rather than every page break.
export const onVercel: Effect.Effect<boolean> = siteConfig.pipe(
  Effect.map((site) => site.onVercel),
  Effect.orElseSucceed(() => false)
);

// The commit a deployment is built from, which Vercel gives its builds, for links to the source as it was then.
// Anywhere else, the main branch.
export const sourceRevision: Effect.Effect<string> = trimmed(
  "VERCEL_GIT_COMMIT_SHA"
).pipe(
  Effect.map(Option.getOrElse(() => "main")),
  Effect.orElseSucceed(() => "main")
);
