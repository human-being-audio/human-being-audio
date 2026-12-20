import path from "node:path";

import type { NextConfig } from "next";

import studio from "../studio.json" with { type: "json" };
import { PRODUCTS } from "./lib/catalog.ts";
import { LISTED_LESSONS } from "./lib/lessons.ts";
import { mediaCacheRule } from "./lib/media-cache.ts";
import { codenameRedirects, unlistedRedirects } from "./lib/redirects.ts";
import { buildSecurityHeaders } from "./lib/security-headers.ts";

const root = path.resolve(import.meta.dirname, "..");

const nextConfig: NextConfig = {
  headers() {
    return [
      {
        headers: buildSecurityHeaders({
          isDev: process.env.NODE_ENV !== "production",
        }),
        source: "/:path*",
      },
      mediaCacheRule,
    ];
  },
  images: {
    formats: ["image/avif", "image/webp"],
  },
  // The changelog pages revalidate with the release data and read the notes again when they do, and the monthly
  // email reads them when it runs. The press kit's PNGs are made from the gallery's WebP files on request.
  outputFileTracingIncludes: {
    "/api/email/digest": ["../products/*/docs/releases/*.md"],
    "/plugins/\\[slug\\]/changelog": ["../products/*/docs/releases/*.md"],
    "/press/\\[slug\\]/\\[shot\\]": ["./public/media/*/gallery/*.webp"],
  },
  outputFileTracingRoot: root,
  poweredByHeader: false,
  // The addresses people guess for the policies lead to the section that answers them. Temporary,
  // so any of them can become a page of its own later without browsers remembering the redirect.
  redirects() {
    const apex = new URL(studio.website).host;
    return [
      {
        destination: `${studio.website}/:path*`,
        has: [{ type: "host" as const, value: `www.${apex}` }],
        permanent: true,
        source: "/:path*",
      },
      {
        destination: "/learn#blind-corner",
        permanent: false,
        source: "/learn/blind-corner",
      },
      { destination: "/terms", permanent: false, source: "/legal" },
      { destination: "/terms#refunds", permanent: false, source: "/refunds" },
      ...["/license", "/licence", "/eula"].map((source) => ({
        destination: "/terms#license",
        permanent: false,
        source,
      })),
      ...codenameRedirects(PRODUCTS, LISTED_LESSONS),
      ...unlistedRedirects(studio.products, studio.archive),
    ];
  },
  turbopack: { root },
};

export default nextConfig;
