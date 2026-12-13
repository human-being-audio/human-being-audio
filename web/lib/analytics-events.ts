// Every custom event the site counts with Vercel Analytics. A name not on this list would start a
// count of its own that no report reads.
export const ANALYTICS_EVENTS = [
  "buy",
  "download",
  "download_source",
  "checkout_completed",
  "checkout_started",
  "signup",
  "subscribed",
] as const;

export type AnalyticsEvent = (typeof ANALYTICS_EVENTS)[number];

// An event's properties as Vercel Analytics takes them: an object is refused.
export type AnalyticsProperties = Readonly<
  Record<string, string | number | boolean | null | undefined>
>;
