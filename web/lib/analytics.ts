// A URL fragment never reaches the server, and a plug-in's "What's new" link puts the installed
// version there for the changelog page to read; email confirmation links and Polar return URLs carry
// tokens and checkout ids in the query string. No analytics event may carry any of them.
const SENSITIVE_PARAMS = ["token", "checkout_id"] as const;

export const withoutFragment = <Event extends { url: string }>(
  event: Event
): Event => {
  const url = new URL(event.url);
  url.hash = "";
  for (const key of SENSITIVE_PARAMS) {
    url.searchParams.delete(key);
  }
  return { ...event, url: url.href };
};
