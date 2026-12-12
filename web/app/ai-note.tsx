"use client";

import Link from "next/link";
import { useEffect, useRef } from "react";

// Pinned to the bottom on desktop and resting below the footer on phones so sticky chrome stays
// compact. Publishes the pinned height (0px when static) as --ai-note-h so the plug-in page's buy
// bar and scroll padding stay clear of it.
const AiNote = () => {
  const ref = useRef<HTMLElement>(null);
  useEffect(() => {
    const el = ref.current;
    const root = document.documentElement;
    const sync = () => {
      if (el === null) {
        return;
      }
      const pinned = getComputedStyle(el).position === "sticky";
      const height = pinned ? el.getBoundingClientRect().height : 0;
      root.style.setProperty("--ai-note-h", `${height}px`);
    };
    const observer = new ResizeObserver(sync);
    if (el !== null) {
      observer.observe(el);
    }
    window.addEventListener("resize", sync);
    sync();
    return () => {
      observer.disconnect();
      window.removeEventListener("resize", sync);
      root.style.removeProperty("--ai-note-h");
    };
  }, []);
  return (
    <aside aria-label="How our plugins are made" className="ai-note" ref={ref}>
      <p className="wrap">
        Like much modern software, our plugins are written with AI assistance,
        then tested and maintained by people.{" "}
        <Link href="/how-we-build">How we build</Link>
      </p>
    </aside>
  );
};

export default AiNote;
