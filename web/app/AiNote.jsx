"use client";

import Link from "next/link";
import { useEffect, useRef } from "react";

// Pinned to the bottom of every page. Its height wraps with the screen's width, so it publishes the
// measured height as --ai-note-h: the plug-in page's buy bar sits on top of it, and focused or
// linked-to content scrolls clear of it.
export default function AiNote() {
  const ref = useRef(null);
  useEffect(() => {
    const root = document.documentElement;
    const observer = new ResizeObserver(([entry]) => {
      root.style.setProperty("--ai-note-h", `${entry.borderBoxSize[0].blockSize}px`);
    });
    observer.observe(ref.current);
    return () => observer.disconnect();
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
