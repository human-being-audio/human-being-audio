import { STUDIO } from "../lib/catalog.mjs";

// /robots.txt. Every Buy link is a GET to /api/checkout that opens a Polar checkout and counts
// checkout_started, so crawlers stay out of /api/ (the links also carry rel="nofollow").
export default function robots() {
  return {
    rules: { userAgent: "*", allow: "/", disallow: "/api/" },
    sitemap: new URL("/sitemap.xml", STUDIO.website).href,
  };
}
