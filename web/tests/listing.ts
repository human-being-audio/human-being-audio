import { PAID_PRODUCTS_LISTED } from "../lib/listing.ts";

// npm test runs the suite with paid products both listed and hidden.
export const PAID_ONLY = {
  skip: PAID_PRODUCTS_LISTED
    ? false
    : "no paid plug-in is listed: npm test runs it with them listed too",
} as const;
