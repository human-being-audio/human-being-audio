"use client";

import { track } from "@vercel/analytics";
import { useEffect } from "react";

import { clickEvents } from "../lib/analytics-events.ts";
import type { Utm } from "../lib/utm.ts";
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

// The utm_* the visit landed with, if it had any.
const visitUtm = (): Utm | null => {
  const store = sessionStore();
  return store === null ? null : recallUtm(store);
};

// A Buy link takes the visit's utm_* to /api/checkout, which puts them on the order. Rewritten as
// it is followed, so a middle click carries them too.
const carryUtm = (link: HTMLAnchorElement): void => {
  const utm = visitUtm();
  if (utm !== null && link.dataset.track === "buy") {
    link.href = withUtm(link.href, utm);
  }
};

// The email list's form posts the visit's source in its hidden field, for the signup counts.
const carrySource = (event: SubmitEvent): void => {
  const field =
    event.target instanceof HTMLFormElement
      ? event.target.elements.namedItem("source")
      : null;
  const source = visitUtm()?.utm_source;
  if (
    field instanceof HTMLInputElement &&
    field.type === "hidden" &&
    source !== undefined
  ) {
    field.value = source;
  }
};

// One listener for the whole site: a press of any link marked data-track="download" or "buy" counts
// what lib/analytics-events.ts's clickEvents says it sends. The links still work without
// JavaScript; they are just not counted then.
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
      carryUtm(link);
      for (const [name, properties] of clickEvents(
        link.dataset,
        visitUtm()?.utm_source
      )) {
        track(name, properties);
      }
    };
    const onAuxClick = (event: MouseEvent) => {
      const link = trackedLink(event);
      if (link !== null) {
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
