import {
  Clock,
  DateTime,
  Effect,
  Fiber,
  Option,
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
import type { SubscribeReply } from "../lib/email-input.ts";
import {
  classifyEmail,
  EMAIL_ISSUE_MESSAGES,
  normalizeEmail,
  SUBSCRIBE_FAILED_MESSAGE,
} from "../lib/email-input.ts";
import type { TokenCheck } from "../lib/email-list.ts";
import {
  confirmation,
  cronAuthorized,
  DAY_MS,
  LOOK_BACK_DAYS,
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
const NO_STORE = { "cache-control": "no-store" } as const;

// An address as the list keeps it, trimmed and lower-cased: normalizeEmail's rule.
const Address = Schema.String.pipe(
  Schema.decode(SchemaTransformation.trim()),
  Schema.decode(SchemaTransformation.toLowerCase()),
  Schema.check(
    Schema.makeFilter((email: string) => normalizeEmail(email) === email)
  ),
  Schema.brand("EmailAddress")
);

// People never see the "website" field: a form that fills it in, omits it, or duplicates it is a bot.
const PersonForm = Schema.fromFormData(
  Schema.Struct({ website: Schema.Literal("") })
);

// The tags go no further than the count, and signupTags keeps only the ones the site knows.
const SignupForm = Schema.fromFormData(
  Schema.Struct({
    email: Schema.optionalKey(Schema.String),
    product: Schema.optionalKey(Schema.Unknown),
    source: Schema.optionalKey(Schema.Unknown),
  })
);

const ConfirmForm = Schema.fromFormData(
  Schema.Struct({ token: Schema.String })
);

const decodePerson = Schema.decodeUnknownOption(PersonForm);
const decodeSignupForm = Schema.decodeUnknownOption(SignupForm);
const decodeAddress = Schema.decodeUnknownOption(Address);
const decodeConfirm = Schema.decodeUnknownOption(ConfirmForm);

// A posted form, or None for a body that isn't one.
const formOf = (request: Request) =>
  Effect.tryPromise(() => request.formData()).pipe(Effect.option);

const wantsJson = (headers: Headers): boolean =>
  headers
    .get("accept")
    ?.split(",")
    .some(
      (part) => part.split(";")[0]?.trim().toLowerCase() === "application/json"
    ) === true;

const firstForwardedHost = (headers: Headers): string | null => {
  const forwarded = headers.get("x-forwarded-host");
  if (forwarded !== null) {
    const first = forwarded.split(",")[0]?.trim() ?? "";
    if (first.length > 0) {
      return first;
    }
  }
  return headers.get("host");
};

// A browser posting from another site says so in Origin or Sec-Fetch-Site.
const postedFromHere = (headers: Headers): boolean => {
  if (headers.get("sec-fetch-site") === "cross-site") {
    return false;
  }
  const origin = headers.get("origin");
  const host = firstForwardedHost(headers);
  return (
    origin === null || (URL.canParse(origin) && new URL(origin).host === host)
  );
};

const subscribeResponse = (
  url: URL,
  json: boolean,
  reply: SubscribeReply
): Response => {
  if (!json) {
    return statusPage(url, reply.status);
  }
  switch (reply.status) {
    case "sent": {
      return Response.json(reply, { headers: NO_STORE, status: 200 });
    }
    case "address": {
      return Response.json(reply, { headers: NO_STORE, status: 422 });
    }
    case "failed": {
      return Response.json(reply, { headers: NO_STORE, status: 502 });
    }
    default: {
      return reply satisfies never;
    }
  }
};

// Refusing a second mail to an inbox needn't take Resend as long as sending the first, so both answers wait this long.
const SHORTEST_ANSWER = "1 second";

// POST /api/email/subscribe: mails a link to confirm the address, and adds nothing to the list.
// Plain form posts get a 303 to /email; enhanced clients asking for JSON get a typed SubscribeReply.
export const subscribe = Effect.fn("subscribe")(function* (request: Request) {
  const json = wantsJson(request.headers);
  const list = yield* listConfig;
  if (Option.isNone(list)) {
    return json
      ? Response.json(
          { message: "Not found", status: "failed" } satisfies SubscribeReply,
          { headers: NO_STORE, status: 404 }
        )
      : notFound();
  }
  if (!postedFromHere(request.headers)) {
    return new Response("Forbidden", { status: 403 });
  }
  const shortest = yield* Effect.forkChild(Effect.sleep(SHORTEST_ANSWER));
  const url = new URL(request.url);
  const form = yield* formOf(request);
  if (Option.isNone(form)) {
    return subscribeResponse(url, json, {
      issue: "empty",
      message: EMAIL_ISSUE_MESSAGES.empty,
      status: "address",
    });
  }
  // A bot is told it worked.
  if (Option.isNone(decodePerson(form.value))) {
    return subscribeResponse(url, json, { status: "sent" });
  }
  const fields = decodeSignupForm(form.value);
  if (Option.isNone(fields)) {
    return subscribeResponse(url, json, {
      issue: "invalid-chars",
      message: EMAIL_ISSUE_MESSAGES["invalid-chars"],
      status: "address",
    });
  }
  const rawEmail = fields.value.email ?? "";
  const address = decodeAddress(rawEmail);
  if (Option.isNone(address)) {
    const checked = classifyEmail(rawEmail);
    const issue = checked.kind === "error" ? checked.issue : "invalid-chars";
    return subscribeResponse(url, json, {
      issue,
      message: EMAIL_ISSUE_MESSAGES[issue],
      status: "address",
    });
  }
  const { product, source } = fields.value;
  const { idempotencyKey, mail, to } = confirmation(
    address.value,
    url.origin,
    Redacted.value(list.value.signingSecret),
    yield* Clock.currentTimeMillis
  );
  const resend = yield* Resend;
  // False from Resend means the inbox was sent today's link for another spelling of its address. The visitor is
  // answered as if this one had gone: anything else tells a stranger that someone at that inbox asked.
  const answered = yield* resend.sendEmail(to, mail, idempotencyKey).pipe(
    Effect.tap((sent) =>
      sent ? countSignup("signup", signupTags(product, source)) : Effect.void
    ),
    Effect.tapError((error) => Effect.logError("No confirmation mail", error)),
    Effect.option
  );
  yield* Fiber.join(shortest);
  if (Option.isNone(answered)) {
    return subscribeResponse(url, json, {
      message: SUBSCRIBE_FAILED_MESSAGE,
      status: "failed",
    });
  }
  return subscribeResponse(url, json, { status: "sent" });
});

// POST /api/email/confirm: only a signed, unexpired token from the mail adds its address.
export const confirm = Effect.fn("confirm")(function* (request: Request) {
  const list = yield* listConfig;
  if (Option.isNone(list)) {
    return notFound();
  }
  const url = new URL(request.url);
  const sent = Option.flatMap(yield* formOf(request), decodeConfirm);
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
      Effect.forEach(optedInEmails(orders), (email) =>
        resend.upsertContact(email, { resubscribe: false }).pipe(
          Effect.tapError((error) =>
            Effect.logError("A buyer isn't on the list", error)
          ),
          Effect.result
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
    Effect.catch(ordersUnavailable)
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
  const resend = yield* Resend;
  const noDraft = (failure: GithubError | ResendError | Cause.UnknownError) =>
    Effect.logError(
      `No draft made for ${month}`,
      // Effect.try's own message says nothing: why the digest couldn't be composed is its cause.
      failure._tag === "UnknownError" ? failure.cause : failure
    ).pipe(
      Effect.as(
        Response.json({ error: "No draft made", month }, { status: 502 })
      )
    );
  return yield* releasesInMonth(month).pipe(
    // A release without its note here means the notes didn't reach the server: no draft then.
    Effect.flatMap((releases) =>
      Effect.try(() => composeDigest(month, releases, readProductChangelog))
    ),
    Effect.flatMap((mail) =>
      mail === null
        ? Effect.succeed(Response.json({ draft: null, month }))
        : resend
            .createDraft(mail, `What’s new, ${month}`)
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
  const mail = composeLaunch(slug, readProductChangelog);
  if (mail === null) {
    return { kind: "no note" } satisfies LaunchDraft;
  }
  const resend = yield* Resend;
  const id = yield* resend.createDraft(mail);
  return { id, kind: "draft", subject: mail.subject } satisfies LaunchDraft;
});
