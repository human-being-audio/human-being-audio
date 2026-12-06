import { readFileSync } from "node:fs";

// Served directly from the canonical studio mark in design/studio/mark.png (192x192 PNG) so
// Organization structured data has a stable, crawlable logo URL without duplicating binary files.
export const dynamic = "force-static";

const logoBytes = readFileSync(
  new URL("../../../design/studio/mark.png", import.meta.url)
);

export const GET = (): Response =>
  new Response(logoBytes, {
    headers: {
      "Cache-Control": "public, max-age=31536000, immutable",
      "Content-Type": "image/png",
    },
  });
