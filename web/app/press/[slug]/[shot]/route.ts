import { existsSync } from "node:fs";
import { readFile } from "node:fs/promises";
import path from "node:path";

import { Effect } from "effect";

import { STUDIO } from "../../../../lib/catalog.ts";
import type { RequestedShot } from "../../../../server/press.ts";
import { pressPng, requestedShot } from "../../../../server/press.ts";
import { route } from "../../../../server/runtime.ts";

// A press screenshot as a PNG, converted from the WebP the plug-in's page shows when first asked
// for, then cached: rendering all of them at build would add hundreds of megabytes to every deploy.
// next.config.ts traces the WebP files into this route; it runs from web/ or the repository root.
const publicFile = (src: string): string => {
  const fromWeb = path.join(
    /* turbopackIgnore: true */
    process.cwd(),
    "public",
    src
  );
  return existsSync(
    /* turbopackIgnore: true */
    fromWeb
  )
    ? fromWeb
    : path.join(
        /* turbopackIgnore: true */
        process.cwd(),
        "web",
        "public",
        src
      );
};

interface Context {
  params: Promise<{ slug: string; shot: string }>;
}

const NOT_FOUND = (): Response => new Response("Not found", { status: 404 });

const headers = ({ file, shot, slug }: RequestedShot): HeadersInit => ({
  "Cache-Control": "public, max-age=86400, s-maxage=31536000",
  "Content-Disposition": `inline; filename="${slug}-${file}"`,
  "Content-Type": "image/png",
  Link: `<${new URL(shot.src, STUDIO.website).href}>; rel="canonical"`,
  "X-Robots-Tag": "noindex, noimageindex",
});

export const GET = route(
  "GET /press/[slug]/[shot]",
  (_request: Request, context: Context) =>
    requestedShot(context.params).pipe(
      Effect.flatMap((found) =>
        pressPng(
          found,
          () =>
            readFile(
              /* turbopackIgnore: true */
              publicFile(found.shot.src)
            ),
          headers(found)
        )
      ),
      Effect.catchTag("PressShotNotFound", () => Effect.succeed(NOT_FOUND()))
    )
);

// Without its own HEAD, Next.js answers one with GET, converting the picture to say only that it
// exists. RFC 9110 lets a HEAD leave out what only the content decides, here its length.
export const HEAD = route(
  "HEAD /press/[slug]/[shot]",
  (_request: Request, context: Context) =>
    requestedShot(context.params).pipe(
      Effect.map((found) => new Response(null, { headers: headers(found) })),
      Effect.catchTag("PressShotNotFound", () => Effect.succeed(NOT_FOUND()))
    )
);
