"use client";

import Link from "next/link";
import { useEffect, useRef } from "react";

// Pinned to the bottom on desktop and resting below the footer on phones so sticky chrome stays
// compact. Publishes the pinned height (0px when static) as --ai-note-h so the plug-in page's buy
// bar and scroll padding stay clear of it.
export default function AiNote() {
  const ref = useRef(null);
  useEffect(() => {
    const el = ref.current;
    if (!el) return;
    const root = document.documentElement;
    const sync = () => {
      const pinned = getComputedStyle(el).position === "sticky";
      const height = pinned ? el.getBoundingClientRect().height : 0;
      root.style.setProperty("--ai-note-h", `${height}px`);
    };
    const observer = new ResizeObserver(sync);
    observer.observe(el);
    window.addEventListener("resize", sync);
    sync();
    return () => {
      observer.disconnect();
      window.removeEventListener("resize", sync);
      root.style.removeProperty("--ai-note-h");
    };
  }, []);
  return (
    <aside ref={ref} className="ai-note" aria-label="How our plugins are made">
      <p className="wrap">
        Like much modern software, our plugins are written with AI assistance, then tested and
        maintained by people. <Link href="/about#open">How we work</Link>
      </p>
    </aside>
  );
}
