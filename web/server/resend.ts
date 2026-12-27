import { Context, Effect, Layer, Option, Result, Schema } from "effect";
import type { HttpClientError } from "effect/http";
import {
  HttpBody,
  HttpClient,
  HttpClientRequest,
  HttpClientResponse,
} from "effect/http";

import type { Mail } from "../lib/email-list.ts";
import { withoutAddresses } from "../lib/email-list.ts";
import { emailListConfig } from "./config.ts";
import { vendorClient } from "./http.ts";

// Resend's errors keep no request and no body: a contact's path is its address, and a refusal can
// quote it. What each keeps is text with every address taken out, so any of them can be logged.

// The email list's variables aren't all set: Resend is never asked.
export class ResendUnconfigured extends Schema.TaggedError<
  ResendUnconfigured,
  { readonly brand: unique symbol }
>()("ResendUnconfigured", { what: Schema.String }) {
  override get message(): string {
    return `The email list isn't configured, so Resend wasn't asked for the ${this.what}`;
  }
}

// Resend answered, but not with a 2xx. `detail` is the start of its answer, which says why.
export class ResendRefused extends Schema.TaggedError<
  ResendRefused,
  { readonly brand: unique symbol }
>()("ResendRefused", {
  detail: Schema.String,
  status: Schema.Int,
  what: Schema.String,
}) {
  override get message(): string {
    return `Resend refused the ${this.what}: ${this.status} ${this.detail}`;
  }
}

// No answer: the network, a timeout, or Resend down.
export class ResendUnreachable extends Schema.TaggedError<
  ResendUnreachable,
  { readonly brand: unique symbol }
>()("ResendUnreachable", { reason: Schema.String, what: Schema.String }) {
  override get message(): string {
    return `Resend didn't answer the ${this.what}: ${this.reason}`;
  }
}

// An answer that isn't the one Resend's API documents for the request.
export class ResendUndecodable extends Schema.TaggedError<
  ResendUndecodable,
  { readonly brand: unique symbol }
>()("ResendUndecodable", { reason: Schema.String, what: Schema.String }) {
  override get message(): string {
    return `Resend's answer to the ${this.what} isn't the documented one: ${this.reason}`;
  }
}

export type ResendError =
  | ResendUnconfigured
  | ResendRefused
  | ResendUnreachable
  | ResendUndecodable;

// A contact without `unsubscribed` is read as subscribed, a segment list without `data` as no
// segments, and a broadcast answered without an id as a draft with no id to show: a 2xx means
// Resend made it, and the monthly route must not say it didn't.
const Contact = Schema.Struct({
  id: Schema.NonEmptyString,
  unsubscribed: Schema.optional(Schema.Boolean),
});
const Segments = Schema.Struct({
  data: Schema.optional(Schema.Array(Schema.Struct({ id: Schema.String }))),
});
const Created = Schema.Struct({ id: Schema.optional(Schema.String) });
const Broadcasts = Schema.Struct({
  data: Schema.Array(
    Schema.Struct({ id: Schema.String, name: Schema.NullishOr(Schema.String) })
  ),
});

export class Resend extends Context.Service<
  Resend,
  {
    // A mail to one address. Resend sends one mail a key, however often it is asked: false when the
    // key's mail was a different one, so this one wasn't sent.
    readonly sendEmail: (
      to: string,
      mail: Mail,
      idempotencyKey: string
    ) => Effect.Effect<boolean, ResendError>;
    // Puts an address on the list's segment, creating the contact if Resend has none.
    // `resubscribe` is for an address confirmed on the site; a buyer's checkbox never undoes an
    // unsubscribe. True when the call put the address on the list, false when it was there and
    // subscribed already.
    readonly upsertContact: (
      email: string,
      options: { readonly resubscribe: boolean }
    ) => Effect.Effect<boolean, ResendError>;
    // A broadcast to the list, left a draft for the owner to read and send in Resend's
    // dashboard: its id. Given a name, it is the only broadcast of that name: one made already, by
    // an earlier run or a try whose answer was lost, is the answer.
    readonly createDraft: (
      mail: Mail,
      name?: string
    ) => Effect.Effect<string, ResendError>;
  }
>()("web/server/Resend") {}

// What went wrong with one request, as the programs answer it.
const failure =
  (what: string) =>
  (
    error: HttpClientError.HttpClientError | Schema.SchemaError
  ): Effect.Effect<never, ResendError> => {
    if (Schema.isSchemaError(error)) {
      return Effect.fail(
        new ResendUndecodable({ reason: withoutAddresses(error.message), what })
      );
    }
    const { reason } = error;
    if (reason._tag === "StatusCodeError") {
      return reason.response.text.pipe(
        Effect.orElseSucceed(() => ""),
        Effect.flatMap((detail) =>
          Effect.fail(
            new ResendRefused({
              detail: withoutAddresses(detail.slice(0, 300)),
              status: reason.response.status,
              what,
            })
          )
        )
      );
    }
    if (reason._tag === "DecodeError" || reason._tag === "EmptyBodyError") {
      // A parser's message quotes the body it choked on, so only what was wrong is kept.
      return Effect.fail(
        new ResendUndecodable({
          reason:
            reason._tag === "DecodeError"
              ? "its body couldn't be read as JSON"
              : "no body",
          what,
        })
      );
    }
    return Effect.fail(
      new ResendUnreachable({
        reason: withoutAddresses(
          reason.cause instanceof Error
            ? reason.cause.message
            : (reason.description ?? reason._tag)
        ),
        what,
      })
    );
  };

const json = (
  method: "PATCH" | "POST",
  path: string,
  body: unknown,
  headers: Readonly<Record<string, string>> = {}
) =>
  HttpClientRequest.make(method)(path, {
    body: HttpBody.jsonUnsafe(body),
    headers,
  });

const unconfigured = (what: string) =>
  Effect.fail(new ResendUnconfigured({ what }));

export const ResendLive = Layer.effect(
  Resend,
  Effect.gen(function* () {
    const list = yield* emailListConfig;
    if (Option.isNone(list)) {
      return Resend.of({
        createDraft: () => unconfigured("broadcast create"),
        sendEmail: () => unconfigured("email"),
        upsertContact: () => unconfigured("contact read"),
      });
    }
    const { apiKey, from, segmentId } = list.value;
    // Resend allows a few requests a second: a 429 waits a little over one and asks again. A
    // mail carries an idempotency key, so it may go again after any failure; any other change
    // goes again only after a 429, which Resend answers before doing anything.
    const http = (yield* HttpClient.HttpClient).pipe(
      vendorClient({
        baseUrl: "https://api.resend.com",
        headers: {},
        longestWait: "2 seconds",
        retries: 2,
        safeToRepeat: (request) =>
          request.method === "GET" ||
          request.headers["idempotency-key"] !== undefined,
        spacing: "1.1 seconds",
        timeout: "10 seconds",
        token: apiKey,
      })
    );

    const answer = (
      what: string,
      request: HttpClientRequest.HttpClientRequest
    ) =>
      http
        .execute(request)
        .pipe(Effect.catchTag("HttpClientError", failure(what)));

    const read = <S extends Schema.Decoder<unknown>>(
      what: string,
      request: HttpClientRequest.HttpClientRequest,
      schema: S
    ): Effect.Effect<S["Type"], ResendError> =>
      http
        .execute(request)
        .pipe(
          Effect.flatMap(HttpClientResponse.schemaBodyJson(schema)),
          Effect.catchTag(["HttpClientError", "SchemaError"], failure(what))
        );

    // A contact by address or id, or None when Resend has none.
    const contact = (idOrEmail: string) =>
      read(
        "contact read",
        HttpClientRequest.get(`/contacts/${encodeURIComponent(idOrEmail)}`),
        Contact
      ).pipe(
        Effect.asSome,
        Effect.catchIf(
          (error) => error._tag === "ResendRefused" && error.status === 404,
          () => Effect.succeedNone
        )
      );

    return Resend.of({
      createDraft: Effect.fn("Resend.createDraft")(function* (
        mail: Mail,
        name?: string
      ) {
        // No `send`: Resend keeps the broadcast a draft.
        const create = read(
          "broadcast create",
          json("POST", "/broadcasts", {
            from,
            html: mail.html,
            ...(name === undefined ? {} : { name }),
            segment_id: segmentId,
            subject: mail.subject,
            text: mail.text,
          }),
          Created
        ).pipe(Effect.map(({ id = "" }) => id));
        if (name === undefined) {
          return yield* create;
        }
        // Resend takes no idempotency key for a broadcast, so its name tells whether it is there.
        const createOnce = read(
          "broadcast list",
          HttpClientRequest.get("/broadcasts?limit=100"),
          Broadcasts
        ).pipe(
          Effect.map(({ data }) => data.find((made) => made.name === name)),
          Effect.flatMap((made) =>
            made === undefined ? create : Effect.succeed(made.id)
          )
        );
        return yield* createOnce.pipe(
          Effect.catchIf(
            (error) => error._tag !== "ResendRefused" || error.status >= 500,
            () => createOnce
          )
        );
      }),
      sendEmail: Effect.fn("Resend.sendEmail")(function* (
        to: string,
        mail: Mail,
        idempotencyKey: string
      ) {
        return yield* answer(
          "email",
          json(
            "POST",
            "/emails",
            {
              from,
              html: mail.html,
              subject: mail.subject,
              text: mail.text,
              to: [to],
            },
            { "Idempotency-Key": idempotencyKey }
          )
        ).pipe(
          Effect.as(true),
          // 409: the key's mail is still being sent, or was not this one.
          Effect.catchIf(
            (error): error is ResendRefused =>
              error._tag === "ResendRefused" && error.status === 409,
            ({ detail }) =>
              Effect.succeed(detail.includes("concurrent_idempotent_requests"))
          )
        );
      }),
      upsertContact: Effect.fn("Resend.upsertContact")(function* (
        email: string,
        { resubscribe }: { readonly resubscribe: boolean }
      ) {
        let existing = yield* contact(email);
        if (Option.isNone(existing)) {
          const created = yield* answer(
            "contact create",
            json("POST", "/contacts", {
              email,
              segments: [{ id: segmentId }],
              unsubscribed: false,
            })
          ).pipe(Effect.result);
          if (Result.isSuccess(created)) {
            return true;
          }
          // A second press of Confirm may have created the contact meanwhile: then carry on
          // with it.
          existing = yield* contact(email);
          if (Option.isNone(existing)) {
            return yield* created.failure;
          }
        }
        const { id, unsubscribed } = existing.value;
        const contactPath = `/contacts/${encodeURIComponent(id)}`;
        if (resubscribe) {
          yield* answer(
            "contact update",
            json("PATCH", contactPath, { unsubscribed: false })
          );
        }
        // A buyer is read again on each of the days the daily run looks back over: add them
        // once.
        const { data = [] } = yield* read(
          "segment list",
          HttpClientRequest.get(`${contactPath}/segments`),
          Segments
        );
        if (data.some((segment) => segment.id === segmentId)) {
          return resubscribe && unsubscribed === true;
        }
        yield* answer(
          "segment add",
          HttpClientRequest.post(
            `${contactPath}/segments/${encodeURIComponent(segmentId)}`
          )
        );
        return true;
      }),
    });
  })
);
