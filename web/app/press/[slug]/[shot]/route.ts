import { existsSync } from "node:fs";
import { readFile } from "node:fs/promises";
import path from "node:path";

import sharp from "sharp";

import { isProductSlug } from "../../../../lib/catalog.ts";
import { shotForPng } from "../../../../lib/press.ts";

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

export const GET = async (
  _request: Request,
  context: { params: Promise<{ slug: string; shot: string }> }
): Promise<Response> => {
  const { shot: file, slug } = await context.params;
  const shot = isProductSlug(slug) ? shotForPng(slug, file) : undefined;
  if (shot === undefined) {
    return new Response("Not found", { status: 404 });
  }
  const webp = await readFile(
    /* turbopackIgnore: true */
    publicFile(shot.src)
  );
  const png = await sharp(webp).png().toBuffer();
  return new Response(new Uint8Array(png), {
    headers: {
      "Cache-Control": "public, max-age=86400, s-maxage=31536000",
      "Content-Disposition": `inline; filename="${slug}-${file}"`,
      "Content-Type": "image/png",
    },
  });
};
