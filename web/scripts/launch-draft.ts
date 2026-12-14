import { Effect, Layer, Result } from "effect";
import { FetchHttpClient } from "effect/http";

import { isProductSlug } from "../lib/catalog.ts";
import { launchDraft } from "../server/email-list.ts";
import { ResendLive } from "../server/resend.ts";

// node --env-file=.env.production.local scripts/launch-draft.ts <slug>
// Creates the launch mail for one plug-in as a draft broadcast in Resend, from its newest release
// note, for the owner to read and send in Resend's dashboard. It sends nothing.
const [slug] = process.argv.slice(2);
if (slug === undefined || !isProductSlug(slug)) {
  console.error("Usage: node scripts/launch-draft.ts <product slug>");
  process.exit(2);
}
const made = await Effect.runPromise(
  launchDraft(slug).pipe(
    Effect.result,
    Effect.provide(ResendLive.pipe(Layer.provide(FetchHttpClient.layer)))
  )
);
if (Result.isFailure(made)) {
  console.error(made.failure.message);
  process.exit(1);
}
const draft = made.success;
if (draft.kind === "off") {
  console.error(
    "The email list's variables are not all set: see factory/release/README.md, Email list."
  );
  process.exit(1);
}
if (draft.kind === "no note") {
  console.error(`products/${slug}/docs/releases has no release note.`);
  process.exit(1);
}
console.log(
  `Draft "${draft.subject}" (${draft.id}) is in Resend's Broadcasts, unsent.`
);
