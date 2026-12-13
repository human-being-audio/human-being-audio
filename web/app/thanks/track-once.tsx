"use client";

import { track } from "@vercel/analytics";
import { useEffect } from "react";

import type { AnalyticsEvent } from "../../lib/analytics-events.ts";

interface TrackOnceProps {
  name: AnalyticsEvent;
  param: string;
}

// Counts `name` once per page load, and only when the URL carries the query parameter `param`:
// Polar's return carries ?checkout_id=, a direct visit to the page doesn't. Analytics' track()
// runs in the browser, so the parameter is read here too.
const TrackOnce = ({ name, param }: TrackOnceProps) => {
  useEffect(() => {
    if (new URLSearchParams(window.location.search).has(param)) {
      track(name);
    }
  }, [name, param]);
  return null;
};

export default TrackOnce;
