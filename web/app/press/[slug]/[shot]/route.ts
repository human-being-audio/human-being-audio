import { existsSync } from "node:fs";
import { readFile } from "node:fs/promises";
import path from "node:path";

import sharp from "sharp";

import { isProductSlug } from "../../../../lib/catalog.ts";
import type { ProductSlug } from "../../../../lib/catalog.ts";
import { shotForPng } from "../../../../lib/press.ts";
import type { PressShot } from "../../../../lib/press.ts";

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

const requestedShot = async (
  context: Context
): Promise<
  { file: string; shot: PressShot; slug: ProductSlug } | undefined
> => {
  const { shot: file, slug } = await context.params;
  if (!isProductSlug(slug)) {
    return undefined;
  }
  const shot = shotForPng(slug, file);
  return shot === undefined ? undefined : { file, shot, slug };
};

const headers = (slug: ProductSlug, file: string): HeadersInit => ({
  "Cache-Control": "public, max-age=86400, s-maxage=31536000",
  "Content-Disposition": `inline; filename="${slug}-${file}"`,
  "Content-Type": "image/png",
});

export const GET = async (
  _request: Request,
  context: Context
): Promise<Response> => {
  const found = await requestedShot(context);
  if (found === undefined) {
    return NOT_FOUND();
  }
  const webp = await readFile(
    /* turbopackIgnore: true */
    publicFile(found.shot.src)
  );
  const png = await sharp(webp).png().toBuffer();
  return new Response(new Uint8Array(png), {
    headers: headers(found.slug, found.file),
  });
};

// Without its own HEAD, Next.js answers one with GET, converting the picture to say only that it
// exists. RFC 9110 lets a HEAD leave out what only the content decides, here its length.
export const HEAD = async (
  _request: Request,
  context: Context
): Promise<Response> => {
  const found = await requestedShot(context);
  return found === undefined
    ? NOT_FOUND()
    : new Response(null, { headers: headers(found.slug, found.file) });
};
