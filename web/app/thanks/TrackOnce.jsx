"use client";

import { track } from "@vercel/analytics";
import { useEffect } from "react";

// Counts `name` once per page load, and only when the URL carries the query parameter `param`:
// Polar's return carries ?checkout_id=, a direct visit to the page doesn't. The page stays static,
// so the parameter is read here rather than on the server.
export default function TrackOnce({ name, param }) {
  useEffect(() => {
    if (new URLSearchParams(window.location.search).has(param)) track(name);
  }, [name, param]);
  return null;
}
