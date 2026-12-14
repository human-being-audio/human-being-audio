import { Effect, Schema } from "effect";
import sharp from "sharp";

import { isProductSlug } from "../lib/catalog.ts";
import type { ProductSlug } from "../lib/catalog.ts";
import { shotForPng } from "../lib/press.ts";
import type { PressShot } from "../lib/press.ts";

// The address names no product, or no picture of it.
export class PressShotNotFound extends Schema.TaggedError<
  PressShotNotFound,
  { readonly brand: unique symbol }
>()("PressShotNotFound", {}) {}

class PressShotFailed extends Schema.TaggedError<
  PressShotFailed,
  { readonly brand: unique symbol }
>()("PressShotFailed", {
  cause: Schema.Defect(),
  file: Schema.String,
  slug: Schema.String,
  step: Schema.Literals(["read", "converted"]),
}) {}

export interface RequestedShot {
  readonly file: string;
  readonly shot: PressShot;
  readonly slug: ProductSlug;
}

// The picture /press/<slug>/<file> names, as the route's params give them.
export const requestedShot = Effect.fn("requestedShot")(function* (
  params: Promise<{ readonly slug: string; readonly shot: string }>
) {
  const { shot: file, slug } = yield* Effect.promise(() => params);
  if (!isProductSlug(slug)) {
    return yield* new PressShotNotFound();
  }
  const shot = shotForPng(slug, file);
  if (shot === undefined) {
    return yield* new PressShotNotFound();
  }
  return { file, shot, slug } satisfies RequestedShot;
});

// The picture as a PNG, converted from the WebP `read` gives. A WebP that can't be read or
// converted is logged with the picture it was and answered 500.
export const pressPng = Effect.fn("pressPng")(
  function* (
    { file, slug }: RequestedShot,
    read: () => Promise<Buffer>,
    headers: HeadersInit
  ) {
    const webp = yield* Effect.tryPromise({
      catch: (cause) =>
        new PressShotFailed({ cause, file, slug, step: "read" }),
      try: read,
    });
    const png = yield* Effect.tryPromise({
      catch: (cause) =>
        new PressShotFailed({ cause, file, slug, step: "converted" }),
      try: () => sharp(webp).png().toBuffer(),
    });
    return new Response(new Uint8Array(png), { headers });
  },
  Effect.catchTag("PressShotFailed", ({ cause, file, slug, step }) =>
    Effect.logError(
      `The press PNG ${slug}/${file} could not be made: its WebP could not be ${step}`,
      cause
    ).pipe(Effect.as(new Response(null, { status: 500 })))
  )
);
