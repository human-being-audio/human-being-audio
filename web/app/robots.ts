import type { MetadataRoute } from "next";

import { STUDIO } from "../lib/catalog.ts";

// /robots.txt. Every Buy link is a GET to /api/checkout that opens a Polar checkout and counts
// checkout_started, so crawlers stay out of /api/ (the links also carry rel="nofollow").
const robots = (): MetadataRoute.Robots => ({
  rules: { allow: "/", disallow: "/api/", userAgent: "*" },
  sitemap: new URL("/sitemap.xml", STUDIO.website).href,
});

export default robots;
