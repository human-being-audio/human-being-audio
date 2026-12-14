import {
  Clock,
  DateTime,
  Effect,
  Option,
  pipe,
  Redacted,
  Result,
  Schema,
  SchemaTransformation,
  Stream,
} from "effect";
import type { Cause } from "effect";

import type { ProductSlug } from "../lib/catalog.ts";
import { readProductChangelog } from "../lib/changelog-fs.ts";
import { composeDigest, composeLaunch, previousMonth } from "../lib/digest.ts";
import type { TokenCheck } from "../lib/email-list.ts";
import {
  confirmation,
  cronAuthorized,
  DAY_MS,
  LOOK_BACK_DAYS,
  normalizeEmail,
  optedInEmails,
  signupTags,
  statusPage,
  verifyToken,
} from "../lib/email-list.ts";
import { countSignup } from "./analytics.ts";
import { emailListConfig } from "./config.ts";
import type { GithubError } from "./github.ts";
import type { PolarError } from "./polar.ts";
import { Polar } from "./polar.ts";
import { releasesInMonth } from "./releases.ts";
import type { ResendError } from "./resend.ts";
import { Resend } from "./resend.ts";

// The list's variables, None until all are set (config.ts). Reading the environment can't fail,
// and if it ever did the list would be off rather than a page broken.
const listConfig = emailListConfig.pipe(
  Effect.orElseSucceed(() => Option.none())
);

// Whether the list is on: a page shows its form, and mentions the list, only then.
export const emailListOn: Effect.Effect<boolean> = listConfig.pipe(
  Effect.map(Option.isSome)
);

// What the confirm page says of the token its link carries. With the list off there is no secret
// to sign with, so no token is good.
export const tokenCheck = Effect.fn("tokenCheck")(function* (token: unknown) {
  const list = yield* listConfig;
  if (Option.isNone(list)) {
    return { kind: "invalid" } satisfies TokenCheck;
  }
  return verifyToken(
    token,
    Redacted.value(list.value.signingSecret),
    yield* Clock.currentTimeMillis
  );
});

const notFound = () => new Response("Not found", { status: 404 });

// An address as the list keeps it, trimmed and lower-cased: normalizeEmail's rule.
const Address = Schema.String.pipe(
  Schema.decode(SchemaTransformation.trim()),
  Schema.decode(SchemaTransformation.toLowerCase())
).check(Schema.makeFilter((email: string) => normalizeEmail(email) === email));

// People never see the "website" field: a form that fills it in, or leaves it out, is a bot.
const Person = Schema.Struct({ website: Schema.Literal("") });

// The tags go no further than the count, and signupTags keeps only the ones the site knows.
const Signup = Schema.Struct({
  email: Address,
  product: Schema.optional(Schema.String),
  source: Schema.optional(Schema.String),
});

const Confirm = Schema.Struct({ token: Schema.String });

// A posted form, or None for a body that isn't one.
const formOf = (request: Request) =>
  Effect.tryPromise(() => request.formData()).pipe(Effect.option);

// A form's text fields as FormData.get reads them, each its first value: a file is no text.
const textOf = (form: FormData, names: readonly string[]) =>
  Object.fromEntries(
    names.flatMap((name) => {
      const value = form.get(name);
      return typeof value === "string" ? [[name, value]] : [];
    })
  );

// A browser posting from another site says so in Origin; the host it posted to is this one.
const postedFromHere = (headers: Headers): boolean => {
  const origin = headers.get("origin");
  const host = headers.get("x-forwarded-host") ?? headers.get("host");
  return (
    origin === null || (URL.canParse(origin) && new URL(origin).host === host)
  );
};

// POST /api/email/subscribe: mails a link to confirm the address, and adds nothing to the list.
// Every answer is a redirect to /email, which says what happened.
export const subscribe = Effect.fn("subscribe")(function* (request: Request) {
  const list = yield* listConfig;
  if (Option.isNone(list)) {
    return notFound();
  }
  if (!postedFromHere(request.headers)) {
    return new Response("Forbidden", { status: 403 });
  }
  const url = new URL(request.url);
  const form = yield* formOf(request);
  if (Option.isNone(form)) {
    return statusPage(url, "address");
  }
  const fields = textOf(form.value, ["email", "product", "source", "website"]);
  // A bot is told it worked.
  if (!Schema.is(Person)(fields)) {
    return statusPage(url, "sent");
  }
  const signup = Schema.decodeUnknownOption(Signup)(fields);
  if (Option.isNone(signup)) {
    return statusPage(url, "address");
  }
  const { email, product, source } = signup.value;
  const { idempotencyKey, mail, to } = confirmation(
    email,
    url.origin,
    Redacted.value(list.value.signingSecret),
    yield* Clock.currentTimeMillis
  );
  const resend = yield* Resend;
  const sent = yield* resend.sendEmail(to, mail, idempotencyKey).pipe(
    Effect.tapError((error) => Effect.logError("No confirmation mail", error)),
    Effect.option
  );
  if (Option.isNone(sent)) {
    return statusPage(url, "failed");
  }
  yield* countSignup("signup", signupTags(product, source));
  return statusPage(url, "sent");
});

// POST /api/email/confirm: only a signed, unexpired token from the mail adds its address.
export const confirm = Effect.fn("confirm")(function* (request: Request) {
  const list = yield* listConfig;
  if (Option.isNone(list)) {
    return notFound();
  }
  const url = new URL(request.url);
  const sent = (yield* formOf(request)).pipe(
    Option.flatMap((form) =>
      Schema.decodeUnknownOption(Confirm)(textOf(form, ["token"]))
    )
  );
  if (Option.isNone(sent)) {
    return statusPage(url, "invalid");
  }
  const check = verifyToken(
    sent.value.token,
    Redacted.value(list.value.signingSecret),
    yield* Clock.currentTimeMillis
  );
  if (check.kind !== "ok") {
    return statusPage(url, check.kind);
  }
  const resend = yield* Resend;
  const joined = yield* resend
    .upsertContact(check.email, { resubscribe: true })
    .pipe(
      Effect.tapError((error) =>
        Effect.logError("A confirmed address isn't on the list", error)
      ),
      Effect.option
    );
  if (Option.isNone(joined)) {
    return statusPage(url, "failed");
  }
  // A second press, or an address already on the list, is not another subscriber.
  if (joined.value) {
    yield* countSignup("subscribed");
  }
  return statusPage(url, "confirmed");
});

const skipped = () =>
  Response.json({ skipped: "the email list is not configured" });

const unauthorized = () => new Response("Unauthorized", { status: 401 });

const MAX_PAGES = 50;

const ordersUnavailable = (error: PolarError) =>
  Effect.logError("Polar orders unavailable", error).pipe(
    Effect.as(
      Response.json({ error: "Polar orders unavailable" }, { status: 502 })
    )
  );

// GET /api/email/buyers, daily: every buyer who ticked the box in the last few days goes on the
// list, one at a time, under Resend's rate limit. Running over days already done changes nothing,
// so a missed day is caught up by the next. One that fails doesn't stop the rest.
export const addOptedInBuyers = Effect.fn("addOptedInBuyers")(function* (
  request: Request
) {
  const list = yield* listConfig;
  if (Option.isNone(list)) {
    return skipped();
  }
  if (!cronAuthorized(request, Redacted.value(list.value.cronSecret))) {
    return unauthorized();
  }
  const since = DateTime.makeUnsafe(
    (yield* Clock.currentTimeMillis) - LOOK_BACK_DAYS * DAY_MS
  );
  const polar = yield* Polar;
  const resend = yield* Resend;
  return yield* Stream.runCollect(
    polar.orders({
      createdAfter: DateTime.formatIso(since),
      pages: MAX_PAGES,
      status: "paid",
    })
  ).pipe(
    Effect.flatMap((orders) =>
      pipe(
        optedInEmails(orders),
        Effect.forEach((email) =>
          resend.upsertContact(email, { resubscribe: false }).pipe(
            Effect.tapError((error) =>
              Effect.logError("A buyer isn't on the list", error)
            ),
            Effect.result
          )
        )
      )
    ),
    Effect.map((results) => {
      const failed = results.filter(Result.isFailure).length;
      const listed = results.length - failed;
      return Response.json(
        { listed, failed },
        { status: failed > 0 ? 502 : 200 }
      );
    }),
    Effect.catchTags({
      PolarRefused: ordersUnavailable,
      PolarUnconfigured: ordersUnavailable,
      PolarUndecodable: ordersUnavailable,
      PolarUnreachable: ordersUnavailable,
    })
  );
});

// GET /api/email/digest, monthly: last month's plug-in releases as one "What's new", created in
// Resend as a draft for the owner to read and send. No releases, no draft.
export const digestDraft = Effect.fn("digestDraft")(function* (
  request: Request
) {
  const list = yield* listConfig;
  if (Option.isNone(list)) {
    return skipped();
  }
  if (!cronAuthorized(request, Redacted.value(list.value.cronSecret))) {
    return unauthorized();
  }
  const month = previousMonth(yield* Clock.currentTimeMillis);
  const { postalAddress } = list.value;
  const resend = yield* Resend;
  const noDraft = (failure: GithubError | ResendError | Cause.UnknownError) =>
    Effect.logError(
      `No draft made for ${month}`,
      // GitHub's error and a release note's keep their reason as the cause.
      failure._tag === "GithubError" || failure._tag === "UnknownError"
        ? failure.cause
        : failure
    ).pipe(
      Effect.as(
        Response.json({ error: "No draft made", month }, { status: 502 })
      )
    );
  return yield* releasesInMonth(month).pipe(
    // A release without its note here means the notes didn't reach the server: no draft then.
    Effect.flatMap((releases) =>
      Effect.try(() =>
        composeDigest(month, releases, readProductChangelog, postalAddress)
      )
    ),
    Effect.flatMap((mail) =>
      mail === null
        ? Effect.succeed(Response.json({ draft: null, month }))
        : resend
            .createDraft(mail)
            .pipe(Effect.map((draft) => Response.json({ draft, month })))
    ),
    Effect.catch(noDraft)
  );
});

export type LaunchDraft =
  | { readonly kind: "off" }
  | { readonly kind: "no note" }
  | { readonly kind: "draft"; readonly id: string; readonly subject: string };

// scripts/launch-draft.ts: the launch mail for one plug-in, from its newest release note, as a
// draft broadcast for the owner to read and send in Resend's dashboard.
export const launchDraft = Effect.fn("launchDraft")(function* (
  slug: ProductSlug
) {
  const list = yield* listConfig;
  if (Option.isNone(list)) {
    return { kind: "off" } satisfies LaunchDraft;
  }
  const mail = composeLaunch(
    slug,
    readProductChangelog,
    list.value.postalAddress
  );
  if (mail === null) {
    return { kind: "no note" } satisfies LaunchDraft;
  }
  const resend = yield* Resend;
  const id = yield* resend.createDraft(mail);
  return { id, kind: "draft", subject: mail.subject } satisfies LaunchDraft;
});
