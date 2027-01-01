import type { Duration } from "effect";
import {
  Cache,
  Cause,
  Context,
  Effect,
  Exit,
  Layer,
  Option,
  Schema,
  SchemaTransformation,
  Stream,
  Struct,
} from "effect";
import type { HttpClientError } from "effect/http";
import {
  HttpBody,
  HttpClient,
  HttpClientRequest,
  HttpClientResponse,
} from "effect/http";

import { STUDIO } from "../lib/catalog.ts";
import type { CheckoutCreate } from "../lib/checkout.ts";
import { POLAR_API } from "../lib/store.ts";
import { polarConfig } from "./config.ts";
import { vendorClient } from "./http.ts";

const why = (cause: unknown): string =>
  cause instanceof Error ? cause.message : String(cause);

// No POLAR_ACCESS_TOKEN: this deployment sells nothing, and Polar is never asked.
export class PolarUnconfigured extends Schema.TaggedError<
  PolarUnconfigured,
  { readonly brand: unique symbol }
>()("PolarUnconfigured", { what: Schema.String }) {
  override get message(): string {
    return `No POLAR_ACCESS_TOKEN to ask Polar for the ${this.what}`;
  }
}

// Polar answered, but not with a 2xx. `detail` is the start of its answer, which says why: a 422
// names the field it refused.
export class PolarRefused extends Schema.TaggedError<
  PolarRefused,
  { readonly brand: unique symbol }
>()("PolarRefused", {
  detail: Schema.String,
  status: Schema.Int,
  what: Schema.String,
}) {
  override get message(): string {
    return `Polar refused the ${this.what}: ${this.status} ${this.detail}`;
  }
}

// No answer: the network, a timeout, or Polar down.
export class PolarUnreachable extends Schema.TaggedError<
  PolarUnreachable,
  { readonly brand: unique symbol }
>()("PolarUnreachable", { cause: Schema.Defect(), what: Schema.String }) {
  override get message(): string {
    return `Polar didn't answer the ${this.what}: ${why(this.cause)}`;
  }
}

// An answer that isn't the one Polar's API documents for the request.
export class PolarUndecodable extends Schema.TaggedError<
  PolarUndecodable,
  { readonly brand: unique symbol }
>()("PolarUndecodable", { cause: Schema.Defect(), what: Schema.String }) {
  override get message(): string {
    return `Polar's answer to the ${this.what} isn't the documented one: ${why(this.cause)}`;
  }
}

export type PolarError =
  | PolarUnconfigured
  | PolarRefused
  | PolarUnreachable
  | PolarUndecodable;

const Metadata = Schema.Record(Schema.String, Schema.Unknown);
const Named = Schema.Struct({ name: Schema.String });

// A checkout session, as Polar answers both its creation and a lookup.
export const Checkout = Schema.Struct({
  created_at: Schema.DateTimeUtcFromString,
  customer_id: Schema.NullOr(Schema.String),
  expires_at: Schema.DateTimeUtcFromString,
  id: Schema.String,
  metadata: Metadata,
  product: Schema.optional(Schema.NullOr(Named)),
  products: Schema.optional(Schema.Array(Named)),
  status: Schema.String,
  url: Schema.String.check(Schema.isStartingWith("https://")),
});
export type PolarCheckout = typeof Checkout.Type;

// A sale reads only where to send the buyer, so no other field of Polar's answer can stop it.
const CreatedCheckout = Checkout.mapFields(Struct.pick(["id", "url"]));

export const Order = Schema.Struct({
  checkout_id: Schema.NullOr(Schema.String),
  currency: Schema.String,
  // The answers to the product's checkout fields, by slug: the email list's box among them.
  custom_field_data: Schema.optional(Metadata),
  customer: Schema.Struct({
    created_at: Schema.DateTimeUtcFromString,
    email: Schema.optional(Schema.NullOr(Schema.String)),
  }),
  metadata: Metadata,
  net_amount: Schema.Finite,
  refunded_amount: Schema.Finite,
  status: Schema.String,
});
export type PolarOrder = typeof Order.Type;

export const OrderPage = Schema.Struct({
  items: Schema.Array(Order),
  pagination: Schema.Struct({ max_page: Schema.Int, total_count: Schema.Int }),
});
export type PolarOrderPage = typeof OrderPage.Type;

export const Price = Schema.Struct({
  amount_type: Schema.String,
  is_archived: Schema.Boolean,
  price_amount: Schema.Finite,
  price_currency: Schema.String,
});

// Polar's custom, free, metered and seat-based prices have no fixed amount. A product keeps only
// the prices that have one, so a product priced another way still reads, and the store watch says
// it has no price rather than that Polar didn't answer.
const Prices = Schema.Array(Schema.Unknown).pipe(
  Schema.decodeTo(
    Schema.Array(Price),
    SchemaTransformation.transform<
      readonly (typeof Price.Encoded)[],
      readonly unknown[]
    >({
      decode: (prices) =>
        prices.flatMap((price) =>
          Option.toArray(Schema.decodeUnknownOption(Price)(price))
        ),
      encode: (prices) => prices,
    })
  )
);

export const Product = Schema.Struct({
  attached_custom_fields: Schema.optional(
    Schema.Array(
      Schema.Struct({
        custom_field: Schema.Struct({
          slug: Schema.String,
          type: Schema.String,
        }),
        required: Schema.Boolean,
      })
    )
  ),
  benefits: Schema.Array(Schema.Struct({ id: Schema.String })),
  id: Schema.String,
  is_archived: Schema.Boolean,
  is_recurring: Schema.Boolean,
  name: Schema.String,
  prices: Prices,
});
export type PolarProduct = typeof Product.Type;

const ProductPage = Schema.Struct({ items: Schema.Array(Product) });

const CustomerSession = Schema.Struct({ customer_portal_url: Schema.String });

// Every order, or every one created after `createdAfter`, in `status`, a page at a time, up to
// `pages` pages.
export interface OrdersQuery {
  readonly createdAfter?: string | undefined;
  readonly pages?: number | undefined;
  readonly status?: string | undefined;
}

export interface PolarStore {
  readonly server: "production" | "sandbox";
  // Whether POLAR_ACCESS_TOKEN is set. The token itself stays in the service.
  readonly token: boolean;
  // POLAR_PRODUCT_IDS: the Polar product of each store key this deployment sells.
  readonly productIds: Readonly<Record<string, string>>;
}

export class Polar extends Context.Service<
  Polar,
  {
    readonly store: PolarStore;
    // A Buy click: Polar's hosted checkout for one product.
    readonly createCheckout: (
      checkout: CheckoutCreate
    ) => Effect.Effect<
      { readonly id: string; readonly url: string },
      PolarError
    >;
    readonly checkout: (id: string) => Effect.Effect<PolarCheckout, PolarError>;
    // A customer's first two orders: enough to tell whether they have only one.
    readonly customerOrders: (
      customerId: string
    ) => Effect.Effect<PolarOrderPage, PolarError>;
    // A customer-portal link that signs the customer in for an hour.
    readonly customerSession: (
      customerId: string
    ) => Effect.Effect<{ readonly customer_portal_url: string }, PolarError>;
    readonly products: (
      ids: readonly string[]
    ) => Effect.Effect<readonly PolarProduct[], PolarError>;
    readonly orders: (
      query: OrdersQuery
    ) => Stream.Stream<PolarOrder, PolarError>;
  }
>()("web/server/Polar") {}

const PAGE_SIZE = 100;

// What went wrong with one request, as the programs answer it.
const failure =
  (what: string) =>
  (
    error: HttpClientError.HttpClientError | Schema.SchemaError
  ): Effect.Effect<never, PolarError> => {
    if (Schema.isSchemaError(error)) {
      return Effect.fail(new PolarUndecodable({ cause: error, what }));
    }
    const { reason } = error;
    if (reason._tag === "StatusCodeError") {
      return reason.response.text.pipe(
        Effect.orElseSucceed(() => ""),
        Effect.flatMap((detail) =>
          Effect.fail(
            new PolarRefused({
              detail: detail.slice(0, 500),
              status: reason.response.status,
              what,
            })
          )
        )
      );
    }
    return Effect.fail(
      reason._tag === "DecodeError" || reason._tag === "EmptyBodyError"
        ? new PolarUndecodable({ cause: error, what })
        : new PolarUnreachable({ cause: error, what })
    );
  };

export const PolarLive = Layer.effect(
  Polar,
  Effect.gen(function* () {
    const { productIds, server, token } = yield* polarConfig;
    const http = yield* HttpClient.HttpClient;
    const client = (timeout: Duration.Input, retries: number) =>
      http.pipe(
        vendorClient({
          baseUrl: POLAR_API[server],
          headers: { "Polar-Version": STUDIO.store.polarVersion },
          longestWait: "2 seconds",
          retries,
          timeout,
          token: Option.getOrUndefined(token),
        })
      );
    // A Buy click waits 8 seconds at most, its retries included. Polar makes a new checkout for
    // each POST, so a retry after a lost answer can leave one unused: it expires on its own, and
    // nothing is charged or sent until the buyer pays on the one they are shown.
    const buying = client("8 seconds", 2);
    // Each of the thanks page's three questions.
    const thanking = client("5 seconds", 2);
    // One read a request: the store watch asks again when Polar blinks.
    const watching = client("8 seconds", 0);
    // Each page of the orders script.
    const reporting = client("15 seconds", 2);

    const ask = <S extends Schema.Decoder<unknown>>(
      what: string,
      via: HttpClient.HttpClient,
      request: HttpClientRequest.HttpClientRequest,
      schema: S
    ): Effect.Effect<S["Type"], PolarError> =>
      Option.isNone(token)
        ? Effect.fail(new PolarUnconfigured({ what }))
        : via
            .execute(request)
            .pipe(
              Effect.flatMap(HttpClientResponse.schemaBodyJson(schema)),
              Effect.catchTag(["HttpClientError", "SchemaError"], failure(what))
            );

    const orderPage = Effect.fn("Polar.orderPage")(function* (
      page: number,
      { createdAfter, pages = Number.POSITIVE_INFINITY, status }: OrdersQuery
    ) {
      const { items, pagination } = yield* ask(
        "orders",
        reporting,
        HttpClientRequest.get("/orders/", {
          urlParams: {
            created_after: createdAfter,
            limit: PAGE_SIZE,
            page,
            status,
          },
        }),
        OrderPage
      );
      return [
        items,
        page < pagination.max_page && page < pages
          ? Option.some(page + 1)
          : Option.none(),
      ] as const;
    });

    const productsCache = yield* Cache.makeWith(
      (key: string) => {
        const ids = key.split(",");
        return ask(
          "products",
          watching,
          HttpClientRequest.get("/products/", {
            urlParams: [
              ...ids.map((id): [string, string] => ["id", id]),
              ["limit", String(PAGE_SIZE)],
            ],
          }),
          ProductPage
        ).pipe(Effect.map(({ items }) => items));
      },
      {
        capacity: 8,
        // Cap Polar reads to at most once a minute per key for successes and 4xx refusals, and
        // once every 5 seconds for transient errors (shorter than store_watch.py's 20-second retry).
        timeToLive: (exit) => {
          if (Exit.isSuccess(exit)) {
            return "60 seconds";
          }
          const error = Cause.findErrorOption(exit.cause);
          if (
            Option.exists(
              error,
              (err) =>
                err._tag === "PolarUnconfigured" ||
                (err._tag === "PolarRefused" &&
                  err.status >= 400 &&
                  err.status < 500)
            )
          ) {
            return "60 seconds";
          }
          return "5 seconds";
        },
      }
    );

    return Polar.of({
      checkout: Effect.fn("Polar.checkout")(function* (id: string) {
        return yield* ask(
          "checkout",
          thanking,
          HttpClientRequest.get(`/checkouts/${id}`),
          Checkout
        );
      }),
      createCheckout: Effect.fn("Polar.createCheckout")(function* (
        checkout: CheckoutCreate
      ) {
        return yield* ask(
          "new checkout",
          buying,
          HttpClientRequest.post("/checkouts/", {
            body: HttpBody.jsonUnsafe(checkout),
          }),
          CreatedCheckout
        );
      }),
      customerOrders: Effect.fn("Polar.customerOrders")(function* (
        customerId: string
      ) {
        return yield* ask(
          "customer's orders",
          thanking,
          HttpClientRequest.get("/orders/", {
            urlParams: { customer_id: customerId, limit: 2 },
          }),
          OrderPage
        );
      }),
      customerSession: Effect.fn("Polar.customerSession")(function* (
        customerId: string
      ) {
        return yield* ask(
          "customer session",
          thanking,
          HttpClientRequest.post("/customer-sessions/", {
            body: HttpBody.jsonUnsafe({ customer_id: customerId }),
          }),
          CustomerSession
        );
      }),
      orders: (query) =>
        Stream.paginate(1, (page: number) => orderPage(page, query)),
      products: Effect.fn("Polar.products")(function* (ids: readonly string[]) {
        if (ids.length === 0) {
          return [];
        }
        return yield* Cache.get(productsCache, ids.join(","));
      }),
      store: { productIds, server, token: Option.isSome(token) },
    });
  })
);
