import { STUDIO } from "./catalog.ts";
import {
  BUNDLE,
  EDITION,
  formatPrice,
  nameOf,
  PLUGIN_PRICE,
  priceOf,
} from "./store.ts";

const bundlePrice = formatPrice(priceOf(BUNDLE));

// The owner's promises to buyers, which the terms, each paid plug-in's offer, the bundle, thanks
// and support all quote. Changing one changes the terms: move UPDATED.terms with it.
export const REFUND_DAYS = 30;
export const SUPPORT_REPLY_DAYS = 3;
export const REFUND_PROMISE = `Full refund within ${REFUND_DAYS} days, no questions asked.`;
// The owner has set neither when the bundle's price goes up nor to what, so the site says only that
// it will.
export const INTRO_PRICE_NOTE = "an introductory price that will go up later";
export const INTRO_PRICE = `${nameOf(BUNDLE)} is ${bundlePrice}, ${INTRO_PRICE_NOTE}.`;
export const PRICE_PROMISE = `Single plugins stay at ${formatPrice(PLUGIN_PRICE)} all year: there are no seasonal sales. ${INTRO_PRICE}`;
// Binding on every sale of the 2027 edition, so it names its years rather than following the
// edition on sale. factory/release/store.py quotes the promise word for word and a repo rule
// compares the two as written, so the promise stays one string literal.
const NEXT_EDITION_OFFER = "All Plugins 2028 for at least 50% off";
export const NEXT_EDITION_PROMISE =
  "Owners of All Plugins 2027 get All Plugins 2028 for at least 50% off.";
export const INTRO_PRICE_KEEPS = `Buying at ${bundlePrice} keeps everything already promised: every paid plugin so far and every one released in ${EDITION}, every update we release to them for good, ${NEXT_EDITION_OFFER}, and the ${REFUND_DAYS}-day refund.`;

export const UPDATED = { privacy: "2026-12-22", terms: "2026-12-19" } as const;

export const POLAR_BUYER_TERMS = "https://polar.sh/legal/checkout-buyer-terms";
export const POLAR_PRIVACY = "https://polar.sh/legal/privacy-policy";
export const RESEND_PRIVACY = "https://resend.com/legal/privacy-policy";
export const VERCEL_ANALYTICS_PRIVACY =
  "https://vercel.com/docs/analytics/privacy-policy";
export const VERCEL_PRIVACY = "https://vercel.com/legal/privacy-notice";
export const GITHUB_PRIVACY =
  "https://docs.github.com/en/site-policy/privacy-policies/github-general-privacy-statement";
export const TRADEMARKS = `${STUDIO.repository}/blob/main/TRADEMARKS.md`;
// A person holds the copyright: the studio is not a company. The repository's README and
// THIRD-PARTY-NOTICES.txt name the same holder (factory/quality/test_repo_rules.py).
export const FOUNDER = "Sean Dearnaley";
export const COPYRIGHT = "© 2026 Sean Dearnaley";
// A rented mailbox, not where anyone lives. Every page's footer and every list mail carry it, and
// the law asks a marketing email for a postal address.
export const POSTAL_ADDRESS =
  "145 Tremont Street, Suite 201-1651, Boston, MA 02111, United States";
export const THIRD_PARTY_NOTICES = `${STUDIO.repository}/blob/main/THIRD-PARTY-NOTICES.txt`;
// Steinberg's usage guidelines ask for a format's line wherever the format is named: the footer
// carries the line of each one the site names, and the manual an installer carries the VST line.
export const STEINBERG_TRADEMARKS = {
  ASIO: "ASIO is a registered trademark of Steinberg Media Technologies GmbH.",
  VST: "VST is a registered trademark of Steinberg Media Technologies GmbH.",
} as const;

// Every earlier wording of a policy page stays readable in the repository's history.
export const policyHistory = (page: "privacy" | "terms"): string =>
  `${STUDIO.repository}/commits/main/web/app/${page}/page.tsx`;

export const formatDate = (date: string): string =>
  new Intl.DateTimeFormat("en-GB", {
    dateStyle: "long",
    timeZone: "UTC",
  }).format(new Date(date));
