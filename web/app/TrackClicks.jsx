"use client";

import { track } from "@vercel/analytics";
import { useEffect } from "react";

// One listener for the whole site: any link marked data-track="download" or "buy" reports a
// custom event with its product (and platform for downloads). The links still work without
// JavaScript; they are just not counted then.
export default function TrackClicks() {
  useEffect(() => {
    function onClick(event) {
      const link = event.target instanceof Element ? event.target.closest("a[data-track]") : null;
      if (!link) return;
      const { track: name, product, os } = link.dataset;
      track(name, os ? { product, os } : { product });
    }
    document.addEventListener("click", onClick);
    return () => document.removeEventListener("click", onClick);
  }, []);
  return null;
}
