import path from "node:path";

import type { NextConfig } from "next";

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
    ];
  },
  images: {
    formats: ["image/avif", "image/webp"],
  },
  // The monthly email reads the release notes when it runs.
  outputFileTracingIncludes: {
    "/api/email/digest": ["../products/*/docs/releases/*.md"],
  },
  outputFileTracingRoot: root,
  poweredByHeader: false,
  // The addresses people guess for the policies lead to the section that answers them. Temporary,
  // so any of them can become a page of its own later without browsers remembering the redirect.
  redirects() {
    return [
      { destination: "/terms", permanent: false, source: "/legal" },
      { destination: "/terms#refunds", permanent: false, source: "/refunds" },
      ...["/license", "/licence", "/eula"].map((source) => ({
        destination: "/terms#license",
        permanent: false,
        source,
      })),
    ];
  },
  turbopack: { root },
};

export default nextConfig;
