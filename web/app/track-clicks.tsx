"use client";

import { track } from "@vercel/analytics";
import { useEffect } from "react";

// One listener for the whole site: any link marked data-track="download" or "buy" reports a
// custom event with its product (and platform for downloads). The links still work without
// JavaScript; they are just not counted then.
const TrackClicks = () => {
  useEffect(() => {
    const onClick = (event: MouseEvent) => {
      const link =
        event.target instanceof Element
          ? event.target.closest<HTMLAnchorElement>("a[data-track]")
          : null;
      if (link === null) {
        return;
      }
      const { track: name, product, os } = link.dataset;
      if (
        name === undefined ||
        name.length === 0 ||
        product === undefined ||
        product.length === 0
      ) {
        return;
      }
      track(
        name,
        os !== undefined && os.length > 0 ? { os, product } : { product }
      );
    };
    document.addEventListener("click", onClick);
    return () => {
      document.removeEventListener("click", onClick);
    };
  }, []);
  return null;
};

export default TrackClicks;
