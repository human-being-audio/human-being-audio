import { STUDIO } from "./catalog.mjs";

// The owner's promises to buyers, which the terms, each paid plug-in's offer, the bundle, thanks
// and support all quote. Changing one changes the terms: move UPDATED.terms with it.
export const REFUND_DAYS = 30;
export const SUPPORT_REPLY_DAYS = 3;
export const REFUND_PROMISE = `Full refund within ${REFUND_DAYS} days, no questions asked.`;

export const UPDATED = { privacy: "2026-12-05", terms: "2026-12-05" };

export const POLAR_BUYER_TERMS = "https://polar.sh/legal/checkout-buyer-terms";
export const POLAR_PRIVACY = "https://polar.sh/legal/privacy-policy";
export const VERCEL_ANALYTICS_PRIVACY = "https://vercel.com/docs/analytics/privacy-policy";
export const VERCEL_PRIVACY = "https://vercel.com/legal/privacy-notice";
export const GITHUB_PRIVACY =
  "https://docs.github.com/en/site-policy/privacy-policies/github-general-privacy-statement";
export const TRADEMARKS = STUDIO.repository + "/blob/main/TRADEMARKS.md";

// Every earlier wording of a policy page stays readable in the repository's history.
export function policyHistory(page) {
  return `${STUDIO.repository}/commits/main/web/app/${page}/page.jsx`;
}

export function formatDate(date) {
  return new Intl.DateTimeFormat("en-GB", { dateStyle: "long", timeZone: "UTC" }).format(new Date(date));
}
