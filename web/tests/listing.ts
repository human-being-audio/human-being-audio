import { PAID_PRODUCTS_LISTED } from "../lib/listing.ts";

// The options of a test of what only a listed paid plug-in does: a Buy link, the bundle, the
// portal. npm test runs the suite a second time with paid plug-ins listed (tests/paid-listed.ts),
// so the test runs there whichever way lib/listing.ts is set.
export const PAID_ONLY = {
  skip: PAID_PRODUCTS_LISTED
    ? false
    : "no paid plug-in is listed: npm test runs it with them listed too",
} as const;
