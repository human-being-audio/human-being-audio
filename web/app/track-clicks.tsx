"use client";

import { track } from "@vercel/analytics";
import { useEffect } from "react";

import { recallUtm, rememberUtm, withUtm } from "../lib/utm.ts";

// Session storage throws where the browser blocks it; the site then just doesn't carry utm_*.
const sessionStore = (): Storage | null => {
  try {
    return window.sessionStorage;
  } catch {
    return null;
  }
};

const trackedLink = (event: MouseEvent): HTMLAnchorElement | null =>
  event.target instanceof Element
    ? event.target.closest<HTMLAnchorElement>("a[data-track]")
    : null;

// A Buy link takes the utm_* the visitor landed with to /api/checkout, which puts them on the
// order. Rewritten as it is followed, so a middle click carries them too.
const carryUtm = (link: HTMLAnchorElement): string | undefined => {
  const store = sessionStore();
  const utm = store === null ? null : recallUtm(store);
  if (utm === null) {
    return undefined;
  }
  link.href = withUtm(link.href, utm);
  return utm.utm_source;
};

// The utm_source the visit landed with, if it had one.
const visitSource = (): string | undefined => {
  const store = sessionStore();
  return store === null ? undefined : recallUtm(store)?.utm_source;
};

// The email list's form posts the visit's source in its hidden field, for the signup counts.
const carrySource = (event: SubmitEvent): void => {
  const field =
    event.target instanceof HTMLFormElement
      ? event.target.elements.namedItem("source")
      : null;
  const source = visitSource();
  if (
    field instanceof HTMLInputElement &&
    field.type === "hidden" &&
    source !== undefined
  ) {
    field.value = source;
  }
};

// One listener for the whole site: any link marked data-track="download" or "buy" reports a
// custom event with its product (and platform for downloads, or the visit's utm_source for Buy).
// Vercel's plan allows an event two properties, so a download from a tagged visit reports its
// source in a second event, download_source. The links still work without JavaScript; they are
// just not counted then.
const TrackClicks = () => {
  useEffect(() => {
    const store = sessionStore();
    if (store !== null) {
      rememberUtm(window.location.search, store);
    }
    const onClick = (event: MouseEvent) => {
      const link = trackedLink(event);
      if (link === null) {
        return;
      }
      const { track: name, product, os } = link.dataset;
      const source = name === "buy" ? carryUtm(link) : undefined;
      if (
        name === undefined ||
        name.length === 0 ||
        product === undefined ||
        product.length === 0
      ) {
        return;
      }
      if (os !== undefined && os.length > 0) {
        track(name, { os, product });
        const from = visitSource();
        if (from !== undefined) {
          track(`${name}_source`, { product, source: from });
        }
      } else if (source === undefined) {
        track(name, { product });
      } else {
        track(name, { product, source });
      }
    };
    const onAuxClick = (event: MouseEvent) => {
      const link = trackedLink(event);
      if (link?.dataset.track === "buy") {
        carryUtm(link);
      }
    };
    document.addEventListener("click", onClick);
    document.addEventListener("auxclick", onAuxClick);
    document.addEventListener("submit", carrySource);
    return () => {
      document.removeEventListener("submit", carrySource);
      document.removeEventListener("click", onClick);
      document.removeEventListener("auxclick", onAuxClick);
    };
  }, []);
  return null;
};

export default TrackClicks;
