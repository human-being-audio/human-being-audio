"use client";

import { Analytics } from "@vercel/analytics/next";

import { withoutFragment } from "../lib/analytics.ts";

const SiteAnalytics = () => <Analytics beforeSend={withoutFragment} />;

export default SiteAnalytics;
