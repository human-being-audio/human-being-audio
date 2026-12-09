import { STUDIO } from "./catalog.ts";

// The owner's promises to buyers, which the terms, each paid plug-in's offer, the bundle, thanks
// and support all quote. Changing one changes the terms: move UPDATED.terms with it.
export const REFUND_DAYS = 30;
export const SUPPORT_REPLY_DAYS = 3;
export const REFUND_PROMISE = `Full refund within ${REFUND_DAYS} days, no questions asked.`;
export const PRICE_PROMISE =
  "Prices are the same all year: there are no seasonal sales.";
// Binding on every sale of the 2027 edition, so it names its years rather than following the
// edition on sale.
export const NEXT_EDITION_PROMISE =
  "Owners of All Plugins 2027 get All Plugins 2028 for at least 50% off.";

export const UPDATED = { privacy: "2026-12-09", terms: "2026-12-06" } as const;

export const POLAR_BUYER_TERMS = "https://polar.sh/legal/checkout-buyer-terms";
export const POLAR_PRIVACY = "https://polar.sh/legal/privacy-policy";
export const RESEND_PRIVACY = "https://resend.com/legal/privacy-policy";
export const VERCEL_ANALYTICS_PRIVACY =
  "https://vercel.com/docs/analytics/privacy-policy";
export const VERCEL_PRIVACY = "https://vercel.com/legal/privacy-notice";
export const GITHUB_PRIVACY =
  "https://docs.github.com/en/site-policy/privacy-policies/github-general-privacy-statement";
export const TRADEMARKS = `${STUDIO.repository}/blob/main/TRADEMARKS.md`;

// Every earlier wording of a policy page stays readable in the repository's history.
export const policyHistory = (page: "privacy" | "terms"): string =>
  `${STUDIO.repository}/commits/main/web/app/${page}/page.tsx`;

export const formatDate = (date: string): string =>
  new Intl.DateTimeFormat("en-GB", {
    dateStyle: "long",
    timeZone: "UTC",
  }).format(new Date(date));
