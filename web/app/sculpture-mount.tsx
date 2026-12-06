"use client";

import { usePathname } from "next/navigation";
import { useEffect, useRef } from "react";

import type { SculptureController } from "./sculpture.ts";

const loadSculpture = async () => await import("./sculpture.ts");

// Mounts the site-wide sculpture once, from the root layout, and rebinds it to each page after a
// navigation: the page's shots, grab zones, catalogue cards and dock are found by their data
// attributes. The stage (renderer, compiled forms, camera) survives the navigation, so the
// sculpture glides from where it stood on the last page to its place on the next. Renders nothing.
const SculptureMount = () => {
  const pathname = usePathname();
  const sculpture = useRef<SculptureController | null>(null);

  useEffect(() => {
    let cancelled = false;
    const mount = async () => {
      try {
        const { createSculpture } = await loadSculpture();
        if (cancelled) {
          return;
        }
        sculpture.current = createSculpture();
        sculpture.current.bind();
      } catch (error) {
        // A chunk-load failure (e.g. deploy skew) would otherwise leave the dock on "3D: loading…".
        if (cancelled) {
          return;
        }
        document.documentElement.dataset.stage = "fallback";
        const backend = document.querySelector("[data-backend]");
        if (backend !== null) {
          backend.textContent = "3D unavailable";
        }
        console.warn("[stage]", error);
      }
    };
    mount().catch(() => {
      // Handled inside mount().
    });
    return () => {
      cancelled = true;
      sculpture.current?.dispose();
      sculpture.current = null;
      delete document.documentElement.dataset.stage;
    };
  }, []);

  useEffect(() => {
    if (pathname.length > 0) {
      sculpture.current?.bind();
    }
  }, [pathname]);

  return null;
};

export default SculptureMount;
